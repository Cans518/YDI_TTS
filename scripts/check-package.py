"""Inspect the final archives before upload, including historical/stale build outputs."""
from pathlib import Path, PurePosixPath
import sys
import tarfile
import zipfile

targets = {
    "YDI_TTS-Windows-x64.zip": "YDI_TTS.exe",
    "YDI_TTS-Linux-x86_64.tar.gz": "YDI_TTS",
    "YDI_TTS-macOS-arm64.zip": "YDI_TTS.app/Contents/MacOS/YDI_TTS",
    "YDI_TTS-macOS-x86_64.zip": "YDI_TTS.app/Contents/MacOS/YDI_TTS",
}


def verify(path):
    expected = targets[path.name]
    bundle = expected.startswith("YDI_TTS.app/")
    license_path = "YDI_TTS.app/Contents/Resources/LICENSE" if bundle else "LICENSE"
    if path.suffix == ".zip":
        with zipfile.ZipFile(path) as archive:
            names = [x.filename for x in archive.infolist() if not x.is_dir()]
            binary = archive.read(expected)
            programs = [
                name for name in names
                if name.startswith("YDI_TTS.app/Contents/MacOS/") or name.lower().endswith(".exe")
            ]
    else:
        with tarfile.open(path) as archive:
            files = [(str(PurePosixPath(x.name)), x) for x in archive if x.isfile()]
            names = [name for name, _ in files]
            programs = [name for name, entry in files if entry.mode & 0o111]
            binary = next((archive.extractfile(entry).read() for name, entry in files if name == expected), b"")
    if programs != [expected] or names.count(license_path) != 1 or not binary:
        raise SystemExit(f"Incomplete package: {path}")
    if bundle and names.count("YDI_TTS.app/Contents/Info.plist") != 1:
        raise SystemExit(f"Incomplete macOS bundle: {path}")
    for name in names:
        lower = name.lower()
        if "mock" in lower or "ydi_tests" in lower or "ui" in PurePosixPath(lower).parts:
            raise SystemExit(f"Unexpected file: {name}")
    for marker in ("MockTransport", "DemoTransport", "虚拟模块（正常）", "无硬件测试模式", "demo-state"):
        if marker.encode() in binary or marker.encode("utf-16-le") in binary:
            raise SystemExit(f"Test code in {path}: {marker}")
    print(f"Verified {path.name}: {expected}")


if __name__ == "__main__":
    packages = list(Path("packages").iterdir())
    if "--all" in sys.argv:
        if {p.name for p in packages} != set(targets):
            raise SystemExit("Expected the four release archives")
    elif len(packages) != 1:
        raise SystemExit("Expected one platform archive")
    for package in packages:
        verify(package)
