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
    if path.suffix == ".zip":
        with zipfile.ZipFile(path) as archive:
            names = [x.filename for x in archive.infolist() if not x.is_dir()]
            binary = archive.read(expected)
    else:
        with tarfile.open(path) as archive:
            names = [str(PurePosixPath(x.name)) for x in archive if x.isfile()]
            binary = archive.extractfile("./" + expected).read()
    if names.count(expected) != 1 or not any(n.endswith("/LICENSE") or n == "LICENSE" for n in names):
        raise SystemExit(f"Incomplete package: {path}")
    for name in names:
        lower = name.lower()
        if "mock" in lower or "ydi_tests" in lower or (lower.endswith(".exe") and name != expected):
            raise SystemExit(f"Unexpected program: {name}")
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
