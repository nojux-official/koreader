#!/bin/bash
# Build the NSIS installer from the portable zip produced by `update-win32-zip`.
#
# Usage: mkinstaller.sh <payload.zip> <output.exe> <makensis> <version> [release-date]
#
# The installer ships exactly the bytes that are in the archive, so instead of
# re-deriving the (long) exclusion rules from tools/mkrelease.sh we unpack the
# zip into a scratch directory and point the script at that.
#
# Called from make/win32.mk; runnable by hand:
#   bash platform/win32/nsis/mkinstaller.sh \
#       koreader-win32-....zip /tmp/koreader-setup.exe makensis v2026.07.2-392-gb8a311bcb

set -euo pipefail

ZIP=${1:-}
EXE=${2:-}
MAKENSIS=${3:-}
VERSION=${4:-}
RELEASE_DATE=${5:-$(date +%Y-%m-%d)}

usage() {
    echo "usage: $0 <payload.zip> <output.exe> <makensis> <version> [release-date]" >&2
    exit 2
}

[ -n "${ZIP}" ] && [ -n "${EXE}" ] && [ -n "${MAKENSIS}" ] && [ -n "${VERSION}" ] || usage
[ -f "${ZIP}" ] || {
    echo "ERROR: payload archive not found: ${ZIP}" >&2
    exit 1
}

SCRIPT_DIR=$(cd -- "$(dirname -- "$0")" && pwd)
NSI="${SCRIPT_DIR}/koreader.nsi"
[ -f "${NSI}" ] || {
    echo "ERROR: installer script not found: ${NSI}" >&2
    exit 1
}

ICON="${SCRIPT_DIR}/../koreader.ico"
[ -f "${ICON}" ] || ICON=""

# makensis is a native Windows binary and does not understand /d/... style
# paths, so everything handed to it has to be converted. Fall back to a naive
# translation if cygpath is somehow missing.
winpath() {
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -w -- "$1"
    else
        local p=$1
        case ${p} in
            /*)
                # /d/foo -> d:\foo
                local drive=${p:1:1}
                p=${p:2}
                p="${drive}:${p//\//\\}"
                ;;
        esac
        printf '%s' "${p}"
    fi
}

# Prefer the p7zip build for the same reason make/win32.mk does; `unzip` is an
# acceptable fallback since we only need to read our own archive back.
extract() {
    local archive=$1 dest=$2
    for c in 7z 7zz 7za; do
        if command -v "${c}" >/dev/null 2>&1; then
            "${c}" x -y -bso0 -bsp0 "${archive}" "-o$(winpath "${dest}")" >/dev/null
            return 0
        fi
    done
    if command -v unzip >/dev/null 2>&1; then
        unzip -qq -o "${archive}" -d "${dest}" >/dev/null
        return 0
    fi
    echo "ERROR: need 7z (MSYS2 p7zip) or unzip to unpack ${archive}" >&2
    return 1
}

WORK="${TMPDIR:-/tmp}/win32-installer.$$"
cleanup() { rm -rf "${WORK}"; }
trap cleanup EXIT INT TERM
mkdir -p "${WORK}"

echo "==> Unpacking $(basename -- "${ZIP}")"
extract "${ZIP}" "${WORK}"
PAYLOAD="${WORK}/koreader"
[ -d "${PAYLOAD}" ] || {
    echo "ERROR: ${ZIP} does not contain a top-level koreader/ directory" >&2
    exit 1
}
[ -f "${PAYLOAD}/reader.lua" ] || {
    echo "ERROR: ${PAYLOAD}/reader.lua missing; archive looks wrong" >&2
    exit 1
}

# The flag is what tells the launcher to use %APPDATA% instead of the local
# ./settings. It is the installer's job to write it, so it must not ride along
# inside the payload.
rm -f "${PAYLOAD}/installed.flag"

# VERSION4 has to be four decimal numbers for VIProductVersion; a git describe
# string like v2026.07.2-392-gb8a311bcb becomes 2026.7.2.392. Anything that
# cannot be parsed degrades to 0.0.0.0 rather than breaking the build.
version4() {
    local v=${1#v} base rest commits
    base=${v%%-*}
    rest=${v}
    [ "${base}" != "${v}" ] && rest=${v#*-} || rest=""
    commits=$(printf '%s' "${rest}" | sed -nE 's/^([0-9]+)([.-]|$).*/\1/p')
    local IFS=.
    # shellcheck disable=SC2206
    local -a p=(${base})
    local i
    for i in 0 1 2; do
        case ${p[i]:-} in
            '' | *[!0-9]*) p[i]=0 ;;
            *) p[i]=$((p[i])) ;; # strip leading zeros: 07 -> 7
        esac
    done
    printf '%d.%d.%d.%d' "${p[0]}" "${p[1]}" "${p[2]}" "$((commits))"
}
VERSION4=$(version4 "${VERSION}")

# EstimatedSize in Add/Remove Programs is expressed in kilobytes. Apparent size
# is the honest number here; du's block count would over-report for the many
# small lua/png files.
EST_SIZE=$(
    du -sk --apparent-size -- "${PAYLOAD}" 2>/dev/null || du -sk -- "${PAYLOAD}" 2>/dev/null || echo 0
)
EST_SIZE=${EST_SIZE%%[!0-9]*}
[ -n "${EST_SIZE}" ] || EST_SIZE=0

echo "==> Version ${VERSION} (${VERSION4}), released ${RELEASE_DATE}"
echo "==> Payload $(find "${PAYLOAD}" -type f | wc -l) files, ${EST_SIZE} KiB"

command -v "${MAKENSIS}" >/dev/null 2>&1 || [ -f "${MAKENSIS}" ] || {
    echo "ERROR: makensis not found: ${MAKENSIS}" >&2
    echo "        Install NSIS 3 or pass its full path as the third argument." >&2
    exit 1
}

OUTDIR=$(dirname -- "${EXE}")
[ -n "${OUTDIR}" ] && mkdir -p "${OUTDIR}"

# Stop MSYS from rewriting switches such as -DOUT=C:\... into POSIX paths.
export MSYS2_ARG_CONV_EXCL='*'
export NSIS_CONFIG_LOG=no

set -- \
    -V2 \
    "-DPAYLOAD=$(winpath "${PAYLOAD}")" \
    "-DOUT=$(winpath "$(cd -- "${OUTDIR}" 2>/dev/null && pwd)/$(basename -- "${EXE}")")" \
    "-DVERSION=${VERSION}" \
    "-DVERSION4=${VERSION4}" \
    "-DRELEASE_DATE=${RELEASE_DATE}" \
    "-DEST_SIZE=${EST_SIZE}"
[ -n "${ICON}" ] && set -- "$@" "-DICON=$(winpath "${ICON}")"

echo "==> Compiling installer"
# ARG_CONV_EXCL disables MSYS's own translation, so the script path goes over
# as a native one too.
"${MAKENSIS}" "$@" "$(winpath "${NSI}")"

RESULT=$(cd -- "${OUTDIR}" && pwd)/$(basename -- "${EXE}")
if [ -f "${RESULT}" ]; then
    echo "==> $(basename -- "${EXE}") $(stat -c %s "${RESULT}") bytes"
else
    echo "ERROR: makensis reported success but ${EXE} was not produced" >&2
    exit 1
fi
