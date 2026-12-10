#!/usr/bin/env bash

# Assemble a complete, self-contained Windows KOReader tree from the build
# output produced by `make TARGET=win32 base`.
#
# The generic `all:` rule in the top-level Makefile only knows how to place the
# LuaJIT binary, the runtime DLLs sitting in platform/win32 and the files that
# the base build installs into $(OUTPUT_DIR). Everything Windows-specific that
# cannot be expressed that way is handled here:
#
#   * posix-shim.dll belongs in libs/, not in the application root, because
#     ffi/loadlib.lua finds it through lib_search_path = "libs/?".
#   * leptonica is loaded through ffi.loadlib("leptonica", "6"), i.e. as
#     libleptonica-6.dll, while the base build names the file after the
#     upstream release (libleptonica-1.87.0.dll). Both names ship: the DLLs
#     built against the base package link against the latter.
#   * luasocket, luasec and lua-rapidjson install into common/, but the
#     equivalent of their install step is not always re-run, so they are
#     placed explicitly.
#   * the tree is loaded through `require("json")`, which is dkjson renamed.
#   * fonts, ffi/ and frontend/ need normalising: the generic install steps both
#     land the payload one level too deep and can serve a stale snapshot (see
#     section 5).
#   * koreader.exe / koreader.cmd / start.bat / koreader.ico are the launch
#     entry points (see platform/win32/launcher).
#   * a development tree accumulates probe scripts and build leftovers that
#     must never reach a user.
#
# Running it twice in a row must not change anything.

set -euo pipefail
shopt -s nullglob

if [[ "${1-}" = "-h" || "${1-}" = "--help" ]]; then
    sed -ne '2,/^$/p' "$0"
    exit
fi

if (($# < 2)); then
    echo "USAGE: $0 RELEASE_DIR OUTPUT_DIR [REPO_ROOT]" >&2
    exit 1
fi

release=$(realpath "$1")
output=$(realpath "$2")
root=$(realpath "${3:-${output}/..}")
win32="${root}/platform/win32"

if [[ ! -d ${output} ]]; then
    echo "No build output in ${output}. Run 'make TARGET=win32 base' first." >&2
    exit 1
fi
if [[ ! -f ${release}/reader.lua ]]; then
    echo "${release} does not look like a KOReader tree." >&2
    exit 1
fi

msg() { printf 'win32-stage: %s\n' "$*"; }
have() { type -P "$1" >/dev/null 2>&1; }

# `install -C` rewrites the target only when the content differs, which keeps
# mtimes stable and makes the whole script idempotent.
# A missing source is only a notice: section 4 asserts on the files the
# frontend really cannot start without, so the individual copies stay soft and
# a rebuild that skips one optional module does not abort the whole staging.
place() { # place SRC DEST-FILE [MODE]
    local src=$1 dest=$2 mode=${3:-0644}
    if [[ ! -e ${src} && ! -L ${src} ]]; then
        msg "no ${src} (skipped $(basename "${dest}"))"
        return 0
    fi
    install -d "$(dirname "${dest}")"
    install -m "${mode}" -C "${src}" "${dest}"
}

# {{{ 1. Prune leftovers from a previous development run
#
# Only the application root is touched, so we can never eat a file that the
# base build or the data dir legitimately owns.
prune_root=(
    # probe / scratch scripts written while porting the frontend
    't_*.lua' '*probe*.lua' 'tmp_*.lua' 'test_*.lua' 'check*.lua' 'dbg.lua'
    'dump_*.lua' 'findbad*.lua' 'getters*.lua' 'lodsizes.lua' 'luacheck.lua'
    'ltest.lua' 'repro_*.lua' 'setupprobe.lua' 'shimrun.lua' 'syntaxcheck.lua'
    'traceboot.lua' 'try_*.lua' 'validate.lua' 'gp.lua'
    # scratch output
    '*.bak' '*.diff' '*.err' '*.log' '*.old' '*.orig' '*.out' '*.rej' '*.tmp'
    # not the app's own `luajit.exe`, but its unrenamed MSYS-style twin and any
    # stray copy of a dependency someone dropped next to it
    'luajit' 'lua5.1.dll'
    # the launcher this script installs supersedes hand-written ones
    'koreader.bat'
    # never part of a release
    '.vscode' '__pycache__' 'base'
)
pruned=0
# Note: the patterns must be handed to find, not expanded by the shell, because
# the release path may contain spaces.
for pattern in "${prune_root[@]}"; do
    while IFS= read -r -d '' victim; do
        # Keep the files the frontend itself creates and expects to find.
        case ${pattern} in
            '*.log') [[ ${victim} = */version.log ]] && continue ;;
        esac
        rm -rf -- "${victim}"
        pruned=$((pruned + 1))
    done < <(find "${release}" -mindepth 1 -maxdepth 1 -name "${pattern}" -print0)
done

# libs/ is a flat DLL directory: the base build leaves object files, import
# libraries, headers and debug symbols of its own build there.
while IFS= read -r -d '' victim; do
    case ${victim} in
        *.dll | *.so) ;;
        *)
            rm -rf -- "${victim}"
            pruned=$((pruned + 1))
            ;;
    esac
done < <(find "${release}/libs" -mindepth 1 -maxdepth 1 ! -type d -print0 2>/dev/null)
# The k2pdfopt-adjacent modules are loaded as `libs/<name>.so` through
# package.cpath's "?.so" entry; anything else ending in .so is a Linux leftover
# copied in by hand during the port.
while IFS= read -r -d '' victim; do
    [[ ${victim} == */libkoreader-*.so ]] || {
        rm -f -- "${victim}"
        pruned=$((pruned + 1))
    }
done < <(find "${release}/libs" -mindepth 1 -maxdepth 1 -name '*.so' -print0 2>/dev/null)
((pruned)) && msg "pruned ${pruned} leftover file(s) from a previous run"
# }}}

# {{{ 2. C runtime and the Win32 POSIX shim
for dll in libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll; do
    place "${win32}/${dll}" "${release}/${dll}"
done

shim_src="${win32}/posix-shim.c"
shim_def="${win32}/posix-shim.def"
shim_dll="${win32}/posix-shim.dll"
target="${release}/libs/posix-shim.dll"
CC=${CC:-}
if [[ -z ${CC} ]]; then
    if have x86_64-w64-mingw32-gcc; then
        CC=x86_64-w64-mingw32-gcc
    elif have gcc && [[ $(gcc -dumpmachine) = *-mingw* ]]; then
        CC=gcc
    fi
fi
if [[ -n ${CC} && -f ${shim_src} && (! -e ${target} || ${shim_src} -nt ${target}) ]]; then
    # The prebuilt DLL we track is only a fallback for environments without a
    # MinGW toolchain; building it here keeps a source change from silently
    # shipping the previous binary. The last five libraries are what the Wi-Fi,
    # WinRT and WMI helpers pull in: without them the link fails on Wlan*, Ro*,
    # WindowsCreateString and the COM/OLE/WMI entry points.
    msg "building posix-shim.dll with ${CC}"
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    if (cd "${tmp}" && "${CC}" -shared -O2 -Wall -Wextra -Wno-unused-parameter \
        -o posix-shim.dll "${shim_src}" "${shim_def}" \
        -lws2_32 -liphlpapi -lwinmm -lpsapi -lshell32 \
        -lole32 -loleaut32 -lruntimeobject -lwlanapi -lwbemuuid); then
        place "${tmp}/posix-shim.dll" "${target}"
    else
        msg "WARNING: posix-shim.dll build failed; falling back to the tracked prebuilt DLL"
        rm -f -- "${target}"
    fi
    rm -rf "${tmp}"
    trap - EXIT
fi
[[ -f ${target} ]] || place "${shim_dll}" "${target}"
# }}}

# {{{ 3. Lua interpreter, JSON and leptonica
place "${output}/luajit" "${release}/luajit.exe" 0755
place "${output}/libs/lua51.dll" "${release}/lua51.dll"

# ffi/loadlib.lua probes "libs/libleptonica-6.dll" for ffi.loadlib("leptonica",
# "6"), while libleptonica-1.87.0.dll is what libk2pdfopt.dll imports by name.
leptonica=("${output}"/libs/libleptonica-*.dll)
if ((${#leptonica[@]})); then
    place "${leptonica[0]}" "${release}/libs/$(basename "${leptonica[0]}")"
    place "${leptonica[0]}" "${release}/libs/libleptonica-6.dll"
else
    msg "no libleptonica-*.dll in ${output}/libs"
fi

# The calibre stream message queue (ui/message/streammessagequeue.lua) loads
# these through ffi.loadlib("zmq", "5") / ffi.loadlib("czmq", "4"); MinGW
# builds them unversioned (libzmq.dll, libczmq.dll) and ffi/loadlib.lua falls
# back to the plain name on Windows. Without them, StreamMessageQueue silently
# fails to load and wireless.lua misreports the calibre connect as a
# "handshake timeout". See also base/cmake/CMakeLists.txt: both projects are
# part of the default build on every platform.
if [[ ! -f ${output}/libs/libzmq.dll || ! -f ${output}/libs/libczmq.dll ]]; then
    echo "win32-stage: libzmq.dll and/or libczmq.dll missing from ${output}/libs." >&2
    echo "Build them with 'make TARGET=win32 czmq'." >&2
    exit 1
fi
for dll in libzmq.dll libczmq.dll; do
    place "${output}/libs/${dll}" "${release}/libs/${dll}"
done

# The frontend requires "json", which is dkjson under another name.
place "${output}/thirdparty/dkjson/source/dkjson.lua" "${release}/json.lua"
# }}}

# {{{ 4. Lua C modules and their Lua wrappers, all under common/
#
# setupkoenv.lua sets package.path to "common/?.lua;..." and package.cpath to
# "common/?.so;common/?.dll;...", so `require("socket")` needs common/socket.lua
# next to common/socket/score.dll, and `require("ssl.https")` needs
# common/ssl/https.lua.
place_tree() { # place_tree SRC-DIR DEST-DIR
    [[ -d $1 ]] || return 0
    install -d "$2"
    cp -pr -- "$1/." "$2/"
}
place_tree "${output}/common" "${release}/common"

# luasocket: ltn12/mime/socket at the root, the rest plus the two modules in
# their own subdirectory.
luasock="${output}/thirdparty/luasocket"
place "${luasock}/build/score.dll" "${release}/common/socket/score.dll"
place "${luasock}/build/mcore.dll" "${release}/common/mime/mcore.dll"
for lua in ltn12 mime socket; do
    place "${luasock}/source/src/${lua}.lua" "${release}/common/${lua}.lua"
done
for lua in ftp headers http mbox smtp tp url; do
    place "${luasock}/source/src/${lua}.lua" "${release}/common/socket/${lua}.lua"
done

luasec="${output}/thirdparty/luasec"
place "${luasec}/build/ssl.dll" "${release}/common/ssl.dll"
place "${luasec}/source/src/ssl.lua" "${release}/common/ssl.lua"
place "${luasec}/source/src/https.lua" "${release}/common/ssl/https.lua"
place "${luasec}/source/src/options.lua" "${release}/common/ssl/options.lua"

place "${output}/thirdparty/lua-rapidjson/build/rapidjson.dll" "${release}/common/rapidjson.dll"

# Fail loudly on what the frontend cannot start without.
for required in \
    socket.lua socket/score.dll socket/http.lua mime.lua mime/mcore.dll \
    ssl.lua ssl.dll ssl/https.lua rapidjson.dll lua-ljsqlite3/init.lua; do
    [[ -f ${release}/common/${required} ]] || {
        echo "win32-stage: common/${required} is missing." >&2
        echo "Build it with 'make TARGET=win32 thirdparty'." >&2
        exit 1
    }
done
# }}}

# {{{ 5. Fonts and the ffi tree
#
# The `all:` rule installs the fonts with
#     $(SYMLINK) resources/fonts $(INSTALL_DIR)/koreader/fonts
# and base/Makefile's SKELETON already materialises $(OUTPUT_DIR)/fonts as an
# empty real directory, which the extglob symlink step above copies into
# release/. So release/fonts exists as a directory by the time the font install
# runs, and because MSYS2's `ln -snfr` degrades to a copy, the copy lands
# *inside* it: release/fonts/fonts/{droid,noto,…}. The frontend addresses the
# families directly under fonts/ (frontend/ui/font.lua uses paths like
# "nerdfonts/symbols.ttf"), so the nesting silently hides every bundled font.
#
# The same `ln` degradation breaks ffi/ in a second, nastier way. base/Makefile
# lists $(OUTPUT_DIR)/ffi both in SKELETON (a plain directory target) and as a
# rule that symlinks base/ffi into place; the mkdir rule satisfies the target
# permanently, so the symlink recipe never runs again and $(OUTPUT_DIR)/ffi
# freezes as a one-time snapshot of base/ffi. It silently shipped outdated
# loadlib.lua/posix_h.lua/util.lua and no posix_win32.lua at all, which
# setupkoenv.lua requires unconditionally. Stage both from the repository
# instead of trusting the build output.
if [[ -d ${root}/resources/fonts ]]; then
    install -d "${release}/fonts"
    # `src/.` merges contents into an existing directory instead of nesting.
    cp -pr -- "${root}/resources/fonts/." "${release}/fonts/"
    # Drop the nested copy, the submodule gitfile and the font build patch; a
    # release tree only carries the font families themselves.
    rm -rf -- "${release}/fonts/fonts" "${release}/fonts/.git" "${release}/fonts"/*.patch
    rm -f -- "${release}/fonts/README.md"
    # User-installed fonts live here; the base output dir is empty by design.
    install -d "${release}/fonts/host"
    msg "installed fonts flat"
else
    msg "no ${root}/resources/fonts (skipped fonts)"
fi

if [[ -d ${root}/base/ffi ]]; then
    rm -rf -- "${release}/ffi"
    install -d "${release}/ffi"
    cp -pr -- "${root}/base/ffi/." "${release}/ffi/"
    msg "refreshed ffi/ from base/ffi"
else
    msg "no ${root}/base/ffi (skipped ffi)"
fi

# frontend/ is the same one-time snapshot: the Makefile's install step links it
# once, MSYS `ln` degrades to a copy, and no later rule refreshes it, so
# Lua-only edits stay invisible to the release tree until this re-copy. Stage
# it from the repository for the same reason as ffi/ above.
if [[ -d ${root}/frontend ]]; then
    rm -rf -- "${release}/frontend"
    install -d "${release}/frontend"
    cp -pr -- "${root}/frontend/." "${release}/frontend/"
    msg "refreshed frontend/ from the repository"
else
    msg "no ${root}/frontend (skipped frontend)"
fi

# plugins/ is snapshotted the same way: the generic `all:` rule installs it, and
# that rule resets the whole tree, which is not something we can run against a
# live release directory. Without this, a plugin change (e.g. the calibre ZeroMQ
# capability check) never reaches the staged tree.
if [[ -d ${root}/plugins ]]; then
    rm -rf -- "${release}/plugins"
    install -d "${release}/plugins"
    cp -pr -- "${root}/plugins/." "${release}/plugins/"
    msg "refreshed plugins/ from the repository"
else
    msg "no ${root}/plugins (skipped plugins)"
fi

# Fail loudly on what the frontend cannot start without, exactly like section 4
# does for common/.
for required in ffi/posix_win32.lua ffi/loadlib.lua ffi/util.lua; do
    [[ -f ${release}/${required} ]] || {
        echo "win32-stage: ${required} is missing: KOReader cannot boot." >&2
        exit 1
    }
done
if (($(find "${release}/fonts" -mindepth 2 -type f \
    \( -name '*.ttf' -o -name '*.ttc' -o -name '*.otf' \) -print | wc -l) == 0)); then
    echo "win32-stage: no font files under ${release}/fonts." >&2
    exit 1
fi
# }}}

# {{{ 6. Launch entry points
#
# .cmd/.bat files must be CRLF and must not carry a BOM.
place_dos() { # place_dos SRC DEST
    [[ -f $1 ]] || return 0
    install -d "$(dirname "$2")"
    sed -e 's/\r$//' -e 's/$/\r/' "$1" >"$2"
}
place_dos "${win32}/koreader.cmd" "${release}/koreader.cmd"
place_dos "${win32}/start.bat" "${release}/start.bat"
# Network self-check harness (plan section 7): run netcheck.cmd from the
# release root to re-verify the connectivity gate, the subprocess gap and the
# calibre ZeroMQ staging without booting the UI.
place_dos "${win32}/netcheck.cmd" "${release}/netcheck.cmd"
place "${root}/spec/unit/win32_net_spec.lua" "${release}/spec/unit/win32_net_spec.lua"
place "${win32}/koreader.ico" "${release}/koreader.ico"
# The packaging/how-to-run guide. Kept separate from the upstream README.md so
# a re-stage never clobbers it and the two do not compete for the same name.
place "${win32}/README-portable.md" "${release}/README-portable.md"

if [[ ! -f ${release}/koreader.exe && -f ${win32}/launcher/build.sh ]]; then
    if have gcc && have windres; then
        msg "building the native launcher"
        bash "${win32}/launcher/build.sh" "${release}" "$(git -C "${root}" describe --tags 2>/dev/null |
            sed -ne 's/^v\([0-9][0-9]*\)\.\([0-9][0-9]*\)\.\([0-9][0-9]*\).*/\1 \2 \3/p')"
    else
        msg "no gcc/windres: no native launcher, koreader.cmd is the entry point"
    fi
fi
# }}}

# {{{ 7. Report anything the shipped binaries need but cannot find
if have x86_64-w64-mingw32-objdump || have objdump; then
    OBJDUMP=$(type -P x86_64-w64-mingw32-objdump || type -P objdump)
    missing=0
    deps=$(
        for bin in "${release}"/*.exe "${release}"/*.dll "${release}"/libs/*.dll "${release}"/libs/*.so "${release}"/common/*/*.dll; do
            [[ -f ${bin} ]] || continue
            "${OBJDUMP}" -p "${bin}" 2>/dev/null | awk '/^[ \t]*DLL Name: / { print $3 }'
        done | sort -u
    )
    # objdump reports the names exactly as the import table spells them, which is
    # usually uppercase, so compare case-insensitively.
    shopt -s nocasematch
    while read -r dep; do
        [[ -n ${dep} ]] || continue
        case ${dep} in
            # Provided by Windows itself, or by the SxS manifest in koreader.exe.
            api-ms-* | ext-ms-* | gdi32.dll | kernel32.dll | user32.dll | advapi32.dll | \
                shell32.dll | ole32.dll | oleaut32.dll | uuid.dll | ws2_32.dll | msvcrt.dll | \
                ucrtbase.dll | imm32.dll | winspool.drv | comdlg32.dll | gdiplus.dll | wintab32.dll | \
                version.dll | winmm.dll | dbghelp.dll | iphlpapi.dll | psapi.dll | shlwapi.dll | \
                kernel.app | ntdll.dll | bcrypt.dll | crypt32.dll | secur32.dll | normaliz.dll | \
                setupapi.dll | cfgmgr32.dll | delayimp.dll | wldp.dll | mswsock.dll | dnsapi.dll | \
                ntasn1.dll | nsi.dll | userenv.dll | profapi.dll | wlanapi.dll | rpcrt4.dll | \
                msvcp*.dll | vcruntime*.dll | ucrt*.dll | btk*.dll) continue ;;
        esac
        if [[ ! -e ${release}/${dep} && ! -e ${release}/libs/${dep} ]]; then
            echo "win32-stage: WARNING: something imports ${dep}, which is not in the tree." >&2
            missing=1
        fi
    done <<<"${deps}"
    shopt -u nocasematch
    ((missing)) || msg "all local DLL imports resolve"
fi
# }}}

msg "${release} is ready"
