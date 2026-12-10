#!/usr/bin/env bash

# Audit a staged Windows KOReader tree: is it complete, self-contained and
# free of development leftovers? Exits non-zero on any hard problem.
#
#   check.sh RELEASE_DIR [OBJDUMP]

set -uo pipefail

if (($# < 1)); then
    echo "USAGE: $0 RELEASE_DIR [OBJDUMP]" >&2
    exit 1
fi

release=$(realpath "$1")
objdump=${2:-}
if [[ -z ${objdump} ]]; then
    objdump=$(type -P x86_64-w64-mingw32-objdump || type -P objdump || true)
fi

fail=0
warn=0
ok() { printf '  ok    %s\n' "$*"; }
bad() {
    printf '  FAIL  %s\n' "$*"
    fail=$((fail + 1))
}
hmm() {
    printf '  warn  %s\n' "$*"
    warn=$((warn + 1))
}

[[ -d ${release} ]] || {
    echo "No such directory: ${release}" >&2
    exit 1
}

echo "== entry points =="
for f in luajit.exe reader.lua setupkoenv.lua koreader.cmd start.bat; do
    if [[ -f ${release}/${f} ]]; then
        ok "${f}"
    else
        bad "${f} missing"
    fi
done
if [[ -f ${release}/koreader.exe ]]; then
    ok "koreader.exe (native launcher)"
else
    hmm "koreader.exe missing: only the .cmd launcher is available"
fi
if [[ -f ${release}/koreader.ico ]]; then
    ok "koreader.ico"
else
    hmm "koreader.ico missing: Explorer will show a generic icon"
fi
if [[ -f ${release}/README-portable.md ]]; then
    ok "README-portable.md"
else
    hmm "README-portable.md missing: no packaging guide in the payload"
fi

echo "== launchers use CRLF and have no BOM =="
for f in koreader.cmd start.bat; do
    [[ -f ${release}/${f} ]] || continue
    if [[ $(head -c 3 "${release}/${f}" | od -An -tx1 | tr -d ' \n') = efbbbf ]]; then
        bad "${f} has a UTF-8 BOM (cmd.exe will not run it)"
    # NB: grep cannot be used here. MSYS grep silently drops the CR of a CRLF
    # line before matching, so `grep -q $'\r'` never reports a hit.
    elif (($(tr -dc '\r' <"${release}/${f}" | wc -c) > 0)); then
        ok "${f} is CRLF"
    else
        bad "${f} is LF-only (cmd.exe will misparse it)"
    fi
done

echo "== runtime libraries =="
for f in libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll lua51.dll; do
    if [[ -f ${release}/${f} ]]; then
        ok "${f}"
    else
        bad "${f} missing from the application root"
    fi
done
if [[ -f ${release}/libs/posix-shim.dll ]]; then
    ok "libs/posix-shim.dll"
else
    bad "libs/posix-shim.dll missing (ffi/posix_win32 loads it from libs/?)"
fi
if [[ -f ${release}/libs/libleptonica-6.dll ]]; then
    ok "libs/libleptonica-6.dll"
else
    bad "libs/libleptonica-6.dll missing (ffi.loadlib(\"leptonica\", \"6\"))"
fi
if [[ -f ${release}/json.lua ]]; then
    ok "json.lua"
else
    bad "json.lua missing (require(\"json\"))"
fi

echo "== Lua modules under common/ =="
for f in socket.lua socket/score.dll socket/http.lua socket/url.lua mime.lua \
    mime/mcore.dll ltn12.lua ssl.lua ssl.dll ssl/https.lua ssl/options.lua \
    rapidjson.dll lua-ljsqlite3/init.lua; do
    if [[ -f ${release}/common/${f} ]]; then
        ok "common/${f}"
    else
        bad "common/${f} missing"
    fi
done

echo "== ffi and fonts =="
# setupkoenv.lua requires ffi/posix_win32 unconditionally, and the build output
# can shadow base/ffi with a stale snapshot, so compare against the source.
repo=$(cd "${release}/../.." && pwd)
for f in posix_win32.lua loadlib.lua util.lua posix_h.lua; do
    if [[ -f ${release}/ffi/${f} ]]; then
        ok "ffi/${f}"
    else
        bad "ffi/${f} missing (KOReader cannot boot)"
    fi
done
if [[ -d ${repo}/base/ffi ]]; then
    stale=$(diff -rq "${repo}/base/ffi" "${release}/ffi" 2>&1 | grep -vc '\.git')
    if ((stale == 0)); then
        ok "ffi/ matches base/ffi"
    else
        bad "ffi/ is stale: ${stale} difference(s) from base/ffi"
    fi
else
    hmm "base/ffi not available: could not verify ffi/ is fresh"
fi
# The generic `$(SYMLINK) resources/fonts …` step degrades to a copy *into* an
# existing dir, which hides every family one level too deep.
if [[ -e ${release}/fonts/fonts ]]; then
    bad "fonts/fonts exists: the font families are nested one level too deep"
else
    ok "no nested fonts/fonts"
fi
ttf=$(find "${release}/fonts" -mindepth 2 -maxdepth 2 -type f \
    \( -name '*.ttf' -o -name '*.ttc' -o -name '*.otf' \) 2>/dev/null | wc -l)
if ((ttf > 0)); then
    ok "${ttf} font file(s) directly under fonts/<family>"
else
    bad "no font files under fonts/<family>"
fi
if [[ -d ${release}/fonts/host ]]; then
    ok "fonts/host"
else
    bad "fonts/host missing"
fi
for junk in .git README.md; do
    [[ -e ${release}/fonts/${junk} ]] && bad "fonts/${junk} should not ship"
done

if [[ -n ${objdump} ]]; then
    echo "== PE binaries are native, not MSYS/Cygwin =="
    offenders=$(
        find "${release}" -maxdepth 1 -name '*.exe' -o -maxdepth 1 -name '*.dll' -o \
            -maxdepth 2 -path "${release}/libs/*" -o -maxdepth 2 -path "${release}/common/*" 2>/dev/null |
            sed -n '/\.\(exe\|dll\|so\)$/p' |
            while read -r bin; do
                "${objdump}" -p "${bin}" 2>/dev/null |
                    awk -v b="${bin}" '/DLL Name: (msys-|cygwin)/ { print b ": " $3 }'
            done
    )
    if [[ -z ${offenders} ]]; then
        ok "no binary imports msys-*.dll or cygwin1.dll"
    else
        printf '%s\n' "${offenders}" | while read -r line; do printf '  FAIL  %s\n' "${line}"; done
        fail=$((fail + $(printf '%s\n' "${offenders}" | wc -l)))
    fi

    echo "== local DLL imports resolve =="
    unresolved=$(
        find "${release}" \( -name '*.exe' -o -name '*.dll' -o -name '*.so' \) -print 2>/dev/null |
            while read -r bin; do "${objdump}" -p "${bin}" 2>/dev/null | awk '/^[ \t]*DLL Name: / { print $3 }'; done |
            sort -u |
            while read -r dep; do
                [[ -e ${release}/${dep} || -e ${release}/libs/${dep} ]] || echo "${dep}"
            done
    )
    # Only Windows-owned DLL names are expected; anything else has to be in the tree.
    missing=()
    shopt -s nocasematch
    while read -r dep; do
        [[ -z ${dep} ]] && continue
        case ${dep} in
            # API sets resolved from the OS (or from koreader.exe's SxS manifest).
            api-ms-* | ext-ms-*) continue ;;
            # Libraries that ship with every supported Windows.
            advapi32.dll | bcrypt.dll | cfgmgr32.dll | comdlg32.dll | crypt32.dll | \
                dbghelp.dll | delayimp.dll | dnsapi.dll | gdi32.dll | gdiplus.dll | \
                imm32.dll | iphlpapi.dll | kernel.app | kernel32.dll | kernelbase.dll | \
                msvcrt.dll | msvcp*.dll | mswsock.dll | ntdll.dll | normaliz.dll | nsi.dll | \
                ntasn1.dll | ole32.dll | oleaut32.dll | profapi.dll | psapi.dll | \
                secur32.dll | setupapi.dll | shell32.dll | shlwapi.dll | uiautomationcore.dll | \
                ucrt*.dll | user32.dll | userenv.dll | uuid.dll | vcruntime*.dll | \
                version.dll | winmm.dll | winspool.drv | wintab32.dll | wldp.dll | wlanapi.dll | \
                ws2_32.dll) continue ;;
        esac
        missing+=("${dep}")
    done <<<"${unresolved}"
    shopt -u nocasematch
    if ((${#missing[@]} == 0)); then
        ok "every import is either a system DLL or present in the tree"
    else
        for dep in "${missing[@]}"; do hmm "nothing in the tree provides ${dep} (may be loaded on demand)"; done
    fi
else
    hmm "objdump not available: skipped the PE import audit"
fi

echo "== development leftovers =="
strays=$(find "${release}" -maxdepth 1 \( -name 't_*.lua' -o -name '*probe*.lua' -o -name 'tmp_*.lua' \) 2>/dev/null | wc -l)
if ((strays == 0)); then
    ok "no probe scripts in the application root"
else
    bad "${strays} probe script(s) still in the application root"
fi
for junk in '*.o' '*.a' '*.lib' '*.exp' '*.pdb'; do
    found=$(find "${release}" -maxdepth 2 -name "${junk}" 2>/dev/null | head -n 3)
    [[ -z ${found} ]] || printf '%s\n' "${found}" | while read -r f; do hmm "build artifact in the tree: ${f#"${release}/"}"; done
done

echo "== size =="
payload=$(find "${release}" -type f ! -name '*.dbg' -printf '%s\n' 2>/dev/null | awk '{ s += $1 } END { printf "%.1f", s / 1048576 }')
echo "  ${payload} MiB excluding debug symbols"

echo
if ((fail)); then
    echo "${fail} problem(s), ${warn} warning(s): tree is NOT ready"
    exit 1
fi
echo "clean (${warn} warning(s))"
