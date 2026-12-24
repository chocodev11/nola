import hashlib
import sys
import urllib.request
import xml.etree.ElementTree as ET
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import py7zr

BASE = "https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_6121/qt6_6121_mingw/"
WANT = {
    "qt.qt6.6121.win64_mingw": ("qtbase", "qtdeclarative", "qtsvg", "qttools", "qttranslations", "opengl32sw"),
    "qt.qt6.6121.addons.qtimageformats.win64_mingw": ("qtimageformats",),
    "qt.qt6.6121.addons.qtmultimedia.win64_mingw": ("qtmultimedia",),
    "qt.qt6.6121.addons.qtshadertools.win64_mingw": ("qtshadertools",),
}


def read(url):
    with urllib.request.urlopen(url, timeout=300) as reply:
        return reply.read()


def archives():
    found = []
    for package in ET.fromstring(read(BASE + "Updates.xml")).iter("PackageUpdate"):
        name = package.findtext("Name")
        if name not in WANT:
            continue
        for archive in package.findtext("DownloadableArchives").split(","):
            if archive.strip().startswith(WANT[name]):
                found.append((name, package.findtext("Version") + archive.strip()))
    missing = WANT.keys() - {name for name, _ in found}
    if missing:
        sys.exit(f"missing from the Qt repository: {', '.join(sorted(missing))}")
    return found


def download(entry, folder):
    url = f"{BASE}{entry[0]}/{entry[1]}"
    want = read(url + ".sha1").split()[0].decode()
    data = read(url)
    if hashlib.sha1(data).hexdigest() != want:
        sys.exit(f"checksum mismatch: {url}")
    path = folder / entry[1]
    path.write_bytes(data)
    return path


def main():
    out = Path(sys.argv[1])
    folder = out.with_name(out.name + "-download")
    out.mkdir(parents=True, exist_ok=True)
    folder.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(4) as pool:
        for path in pool.map(lambda entry: download(entry, folder), archives()):
            with py7zr.SevenZipFile(path) as archive:
                archive.extractall(out)
            print("ok", path.name, flush=True)
            path.unlink()
    folder.rmdir()


if __name__ == "__main__":
    main()
