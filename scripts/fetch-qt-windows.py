"""Download an official Windows Qt build straight from Qt's online
repository. Adapted from yapr's script of the same name (yamr needs
qtsvg instead of the qtpdf extension).

aqtinstall 3.3.0 can't read Qt 6.11+'s Windows repo layout (one index per
architecture), so this reads the Updates.xml indexes directly. Needs 7-Zip
(7z) on PATH, or in its default install folder.

    python scripts/fetch-qt-windows.py 6.11.3 msvc2022_64 C:/Qt

Prints "prefix=<CMAKE_PREFIX_PATH>" and appends it to $GITHUB_OUTPUT when
set.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = "https://download.qt.io/online/qtsdkrepository/windows_x86"
# qtbase has Widgets, PrintSupport, Network, Test and windeployqt; qtsvg
# is for SVG images; qttools has LinguistTools, which KSyntaxHighlighting's
# build needs (as it needs Test).
MODULES = ("qtbase", "qtsvg", "qttools")


def fetch(url):
    with urllib.request.urlopen(url, timeout=120) as r:
        return r.read()


def packages(repo):
    root = ET.fromstring(fetch(f"{repo}/Updates.xml"))
    for p in root.findall("PackageUpdate"):
        yield {
            "name": p.findtext("Name"),
            "version": p.findtext("Version"),
            "archives": [a.strip() for a in (p.findtext("DownloadableArchives") or "").split(",") if a.strip()],
        }


def sevenzip():
    found = shutil.which("7z")
    if found:
        return found
    default = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "7-Zip" / "7z.exe"
    if default.exists():
        return str(default)
    sys.exit("7-Zip (7z) not found")


def install(repo, pkg, archives, outdir):
    tool = sevenzip()
    for archive in archives:
        url = f"{repo}/{pkg['name']}/{pkg['version']}{archive}"
        print(f"  {url}", flush=True)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / archive
            with urllib.request.urlopen(url, timeout=600) as r, open(path, "wb") as f:
                shutil.copyfileobj(r, f)
            subprocess.run([tool, "x", "-y", "-bso0", "-bsp0", f"-o{outdir}", str(path)], check=True)


def find(predicate, items, what):
    for item in items:
        if predicate(item):
            return item
    sys.exit(f"not found: {what}")


def main():
    version, arch, outdir = sys.argv[1], sys.argv[2], Path(sys.argv[3]).resolve()
    v = version.replace(".", "")
    outdir.mkdir(parents=True, exist_ok=True)

    repo = f"{ROOT}/desktop/qt6_{v}/qt6_{v}_{arch}"
    pkgs = list(packages(repo))
    base = find(lambda p: p["name"] == f"qt.qt6.{v}.win64_{arch}", pkgs, f"Qt {version} {arch}")
    print(f"Qt {version} {arch}: {base['version']}")
    qtdir = outdir / "qt"
    wanted = [a for a in base["archives"] if a.split("-")[0] in MODULES]
    missing = set(MODULES) - {a.split("-")[0] for a in wanted}
    if missing:
        sys.exit(f"not in Qt {version} {arch}: {', '.join(sorted(missing))}")
    install(repo, base, wanted, qtdir)

    # Older archives unpack under <version>/<arch>/, newer ones flat.
    marker = find(lambda m: True, sorted(qtdir.glob("**/lib/cmake/Qt6Svg")), "Qt prefix")
    prefix = marker.parents[2].as_posix()
    print(f"prefix={prefix}")
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f:
            f.write(f"prefix={prefix}\n")


if __name__ == "__main__":
    main()
