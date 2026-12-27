#!/usr/bin/env bash
# Builds KDE's KSyntaxHighlighting (and the extra-cmake-modules it needs)
# from release tarballs into a prefix, for platforms without a package —
# CI uses it on Linux and macOS. Windows/MSYS2 has a package instead:
# mingw-w64-ucrt-x86_64-syntax-highlighting.
#
# Usage: QT_PREFIX=<qt dir> build-kf6-deps.sh <install prefix> [extra cmake args...]
#   e.g. QT_PREFIX=~/Qt/6.11.3/gcc_64 ./scripts/build-kf6-deps.sh ~/kf6
# Needs: cmake, a C++ compiler, curl, perl. Qt 6.10+ with QtTest.
set -euo pipefail

KF_VERSION=6.32.0
# Published by KDE alongside each tarball (<tarball>.sha256). A function,
# not an associative array: macOS still ships bash 3.2.
expected_sha256() {
    case "$1" in
        extra-cmake-modules) echo 305f4e2b82eb073be6ac3e50ace85578b3c0c409be262ccc51d445449e3d9312 ;;
        syntax-highlighting) echo 561d01001509299ad0578a02365e6bc714f2799724ac5980bc021c1ec2a44a67 ;;
    esac
}

prefix="$1"
shift
mkdir -p "$prefix"
prefix="$(cd "$prefix" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

for name in extra-cmake-modules syntax-highlighting; do
    tarball="$name-$KF_VERSION.tar.xz"
    curl -fsSL -o "$work/$tarball" \
        "https://download.kde.org/stable/frameworks/${KF_VERSION%.*}/$tarball"
    actual="$( (sha256sum "$work/$tarball" 2>/dev/null || shasum -a 256 "$work/$tarball") | cut -d' ' -f1)"
    if [ "$actual" != "$(expected_sha256 "$name")" ]; then
        echo "error: $tarball checksum mismatch ($actual)" >&2
        exit 1
    fi
    tar xJf "$work/$tarball" -C "$work"

    cmake -S "$work/$name-$KF_VERSION" -B "$work/build-$name" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_PREFIX_PATH="$prefix;${QT_PREFIX:-}" \
        -DKDE_INSTALL_LIBDIR=lib \
        -DBUILD_TESTING=OFF \
        -DBUILD_QCH=OFF \
        "$@"
    cmake --build "$work/build-$name" --parallel
    cmake --install "$work/build-$name"
done

echo "KSyntaxHighlighting $KF_VERSION installed in $prefix"
