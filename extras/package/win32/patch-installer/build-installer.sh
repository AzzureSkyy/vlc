#!/bin/sh
# Builds the patch installer from the plugins built by the CI.
#
# build-installer.sh <patched dir> <output dir> [build number]
#
# <patched dir> holds plugins/<dir>/<plugin>.dll, README-FIXES.md, COMMITS
# and SHA256SUMS (the artifact of the win64 job). Every plugin found there
# is put in the installer, which works with any VLC 3.0.x (64-bit).
set -eu

PATCHED=$(cd "$1" && pwd)
mkdir -p "$2"
OUT=$(cd "$2" && pwd)
BUILD=${3:-1}
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$(cd "$HERE/../../../.." && pwd)

BUILT_FOR=$(sed -n 's/^AC_INIT(vlc, *\([0-9.]*\)).*/\1/p' "$SRC/configure.ac")
test -n "$BUILT_FOR"
BRANCH=${BRANCH:-$BUILT_FOR-fixes}
EXE=vlc-3.0-patch-fixes-win64.exe

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

# FOR_EACH_PLUGIN for the NSIS script, with backslashes as on Windows
{
	echo '!macro FOR_EACH_PLUGIN _MACRO'
	(cd "$PATCHED/plugins" && find . -name '*.dll' | sort) | while read -r f; do
		f=${f#./}
		dir=$(dirname "$f" | tr / '\\')
		echo "  !insertmacro \${_MACRO} \"$dir\" \"$(basename "$f")\""
	done
	echo '!macroend'
} > "$WORK/plugins.nsh"
grep -q insertmacro "$WORK/plugins.nsh"
cat "$WORK/plugins.nsh"

makensis -V3 -DPATCHED="$PATCHED" -DPLUGINS_NSH="$WORK/plugins.nsh" \
	-DBUILT_FOR="$BUILT_FOR" -DBUILD="$BUILD" -DBRANCH="$BRANCH" \
	-DOUTFILE="$OUT/$EXE" "$HERE/vlc-patch-fixes.nsi"
cd "$OUT" && sha256sum "$EXE" | tee "$EXE.sha256"
