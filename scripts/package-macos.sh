#!/usr/bin/env bash
# Builds dist/yamr-<version>-macos.dmg from a Release build of yamr.app.
# Needs macdeployqt from the Qt used to build (on PATH, or set MACDEPLOYQT).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="${BUILD_DIR:-$root/build}"
dist="$root/dist"
version="$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\{1,\}\([0-9.]\{1,\}\).*/\1/p' "$root/CMakeLists.txt" | head -1)"
macdeployqt="${MACDEPLOYQT:-$(command -v macdeployqt6 || command -v macdeployqt)}"

stage="$dist/dmg"
rm -rf "$stage"
mkdir -p "$stage"
cp -R "$build/yamr.app" "$stage/"

# Bundle Qt frameworks and plugins into the app.
"$macdeployqt" "$stage/yamr.app" -always-overwrite

# Every library must come from the bundle or the OS. A leftover absolute
# path (e.g. to the CI machine's KSyntaxHighlighting build) would work here
# and crash on users' Macs, so fail the build instead.
leaks="$(find "$stage/yamr.app" -type f \( -perm -u+x -o -name '*.dylib' \) -print0 \
    | xargs -0 otool -L 2>/dev/null \
    | awk '/^\t/ {print $1}' \
    | grep -vE '^(@executable_path|@loader_path|@rpath|/usr/lib/|/System/Library/)' \
    | sort -u || true)"
if [ -n "$leaks" ]; then
    echo "error: app bundle references libraries outside itself:" >&2
    echo "$leaks" >&2
    exit 1
fi

# The release promises a universal app; fail loudly if it isn't.
archs="$(lipo -archs "$stage/yamr.app/Contents/MacOS/yamr")"
echo "yamr.app architectures: $archs"
case "$archs" in
    *arm64*x86_64*|*x86_64*arm64*) ;;
    *) echo "error: expected a universal (arm64 + x86_64) binary" >&2; exit 1 ;;
esac

# macdeployqt rewrites binaries, invalidating signatures; Apple Silicon
# refuses to run unsigned code at all, so re-sign ad hoc. (Not a Developer
# ID signature: users still right-click > Open on first launch.)
codesign --force --deep --sign - "$stage/yamr.app"

# Drag-to-install disk image: the app plus a shortcut to /Applications.
ln -s /Applications "$stage/Applications"
dmg="$dist/yamr-$version-macos.dmg"
rm -f "$dmg"
hdiutil create -volname "yamr $version" -srcfolder "$stage" -ov -format UDZO "$dmg"
rm -rf "$stage"

echo "disk image ready: $dmg"
