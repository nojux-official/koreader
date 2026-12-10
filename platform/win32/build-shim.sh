#!/usr/bin/env bash

# Rebuild posix-shim.dll from source and stage it in both places that load it:
#
#   * platform/win32/posix-shim.dll       (the tracked source-tree copy)
#   * <dist>/koreader/libs/posix-shim.dll (the staged application tree)
#
# The tracked DLL is a manual post-build addition (DEPENDENCIES.md):
# `make TARGET=win32 base` never regenerates it, and stage.sh only rebuilds it
# when a MinGW compiler happens to be on PATH, so a source change can silently
# ship the previous binary. This script records the working invocation for
# this port.

set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "${here}/../.." && pwd)
src="${here}/posix-shim.c"
def="${here}/posix-shim.def"

# The MinGW toolchain lives in the MSYS2 layout; put its bin directory on PATH
# the same way run-build.sh puts shim/bin on PATH for the other build tools.
for d in /d/apps/installed/msys64/ucrt64/bin /d/apps/installed/msys64/mingw64/bin; do
    [[ -d ${d} ]] && export PATH="${d}:${PATH}"
done

have() { type -P "$1" >/dev/null 2>&1; }
CC=${CC:-}
if [[ -z ${CC} ]]; then
    if have x86_64-w64-mingw32-gcc; then
        CC=x86_64-w64-mingw32-gcc
    elif have gcc && [[ $(gcc -dumpmachine) = *-mingw* ]]; then
        CC=gcc
    fi
fi
[[ -n ${CC} ]] || {
    echo "no MinGW gcc found (need mingw-w64-ucrt-x86_64-gcc)" >&2
    exit 1
}

# C: is full on this machine, so keep every build temporary on D:
tmp="${SHIM_TMP:-/d/projects/koreader_windows/tmp}"
mkdir -p "${tmp}"

# The compiler is a *native* Windows binary: with MSYS-style TMP/TEMP
# ("/tmp") its driver cannot map the path, falls back to C:\WINDOWS, and
# dies with "Cannot create temporary file ... Permission denied" (silently
# under MSYSTEM=MSYS).  Hand it a Windows-style path so the build works
# from any MSYS2 shell flavour.
wtmp=$(cygpath -w "${tmp}" 2>/dev/null) || wtmp=${tmp}
export TMP="${wtmp}" TEMP="${wtmp}" TMPDIR="${wtmp}"

work=$(mktemp -d "${tmp}/shim-XXXXXX")
trap 'rm -rf "$work"' EXIT

# The last five libraries are what the Wi-Fi, WinRT and WMI helpers pull in:
# without them the link fails on Wlan*, Ro*, WindowsCreateString and the
# COM/OLE/WMI entry points.
(cd "${work}" && "${CC}" -shared -O2 -Wall -Wextra -Wno-unused-parameter \
    -o posix-shim.dll "${src}" "${def}" \
    -lws2_32 -liphlpapi -lwinmm -lpsapi -lshell32 \
    -lole32 -loleaut32 -lruntimeobject -lwlanapi -lwbemuuid)

cp "${work}/posix-shim.dll" "${here}/posix-shim.dll"
if [[ -d ${root}/koreader-win32-x86_64-w64-mingw32/koreader/libs ]]; then
    cp "${work}/posix-shim.dll" "${root}/koreader-win32-x86_64-w64-mingw32/koreader/libs/posix-shim.dll"
fi
echo "built and staged posix-shim.dll with ${CC}"
