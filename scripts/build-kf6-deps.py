"""Build KDE's KSyntaxHighlighting (and the extra-cmake-modules it needs)
from checksum-pinned release tarballs into a prefix. CI uses it on all
three platforms; Python rather than bash so it runs the same on Windows.

    python scripts/build-kf6-deps.py --qt <qt prefix> <install prefix> [extra cmake args...]
    python scripts/build-kf6-deps.py --qt ~/Qt/6.11.3/gcc_64 ~/kf6 -G Ninja

Needs cmake, a C++ compiler (on Windows, run from an MSVC developer
prompt), and perl. Qt 6.10+ with QtTest.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
from pathlib import Path

KF_VERSION = "6.32.0"
# Published by KDE alongside each tarball (<tarball>.sha256).
SHA256 = {
    "extra-cmake-modules": "305f4e2b82eb073be6ac3e50ace85578b3c0c409be262ccc51d445449e3d9312",
    "syntax-highlighting": "561d01001509299ad0578a02365e6bc714f2799724ac5980bc021c1ec2a44a67",
}


def run(cmd):
    print("+", " ".join(cmd), flush=True)
    subprocess.run(cmd, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--qt", default="", help="Qt prefix (added to CMAKE_PREFIX_PATH)")
    parser.add_argument("prefix", type=Path)
    args, extra = parser.parse_known_args()

    if not shutil.which("perl"):
        sys.exit("error: perl not found (KSyntaxHighlighting's build needs it)")
    prefix = args.prefix.expanduser().resolve()
    prefix.mkdir(parents=True, exist_ok=True)
    search = ";".join(p for p in (prefix.as_posix(), args.qt) if p)
    if args.qt and sys.platform == "win32":
        # The build runs a Qt tool of its own (katehighlightingindexer),
        # and Windows finds its DLLs only on PATH.
        os.environ["PATH"] = str(Path(args.qt) / "bin") + os.pathsep + os.environ["PATH"]
    series = KF_VERSION.rsplit(".", 1)[0]

    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for name, expected in SHA256.items():
            tarball = work / f"{name}-{KF_VERSION}.tar.xz"
            url = f"https://download.kde.org/stable/frameworks/{series}/{tarball.name}"
            print(f"fetching {url}", flush=True)
            with urllib.request.urlopen(url, timeout=300) as r, open(tarball, "wb") as f:
                shutil.copyfileobj(r, f)
            actual = hashlib.sha256(tarball.read_bytes()).hexdigest()
            if actual != expected:
                sys.exit(f"error: {tarball.name} checksum mismatch ({actual})")
            with tarfile.open(tarball) as t:
                try:
                    t.extractall(work, filter="data")
                except TypeError:  # Python without extraction filters
                    t.extractall(work)

            build = work / f"build-{name}"
            run(["cmake", "-S", str(work / f"{name}-{KF_VERSION}"), "-B", str(build),
                 "-DCMAKE_BUILD_TYPE=Release",
                 f"-DCMAKE_INSTALL_PREFIX={prefix.as_posix()}",
                 f"-DCMAKE_PREFIX_PATH={search}",
                 "-DKDE_INSTALL_LIBDIR=lib",
                 "-DBUILD_TESTING=OFF",
                 "-DBUILD_QCH=OFF",
                 *extra])
            run(["cmake", "--build", str(build), "--parallel"])
            run(["cmake", "--install", str(build)])

    print(f"KSyntaxHighlighting {KF_VERSION} installed in {prefix}")


if __name__ == "__main__":
    main()
