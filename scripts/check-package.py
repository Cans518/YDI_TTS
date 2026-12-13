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
EXAMPLES_ARCHIVE = "YDI_TTS-Examples.zip"
REQUIRED_EXAMPLE_FILES = {
    "LICENSE",
    "example/README.md",
    "example/c/ydi_tts_protocol.h",
    "example/c/main.c",
    "example/c/demo_windows.c",
    "example/c/demo_linux.c",
    "example/cpp/ydi_tts_protocol.hpp",
    "example/cpp/main.cpp",
    "example/cpp/demo_windows.cpp",
    "example/cpp/demo_linux.cpp",
    "example/python/ydi_tts.py",
    "example/python/demo.py",
    "example/python/test_protocol.py",
    "example/python/requirements.txt",
}
FORBIDDEN_EXAMPLE_SUFFIXES = (".exe", ".obj", ".o", ".pyc", ".pyo", ".dll", ".so", ".dylib")


def verify_examples(path):
    with zipfile.ZipFile(path) as archive:
        names = [x.filename for x in archive.infolist() if not x.is_dir()]
        if len(names) != len(set(names)):
            raise SystemExit(f"Duplicate entries in {path}")
        for name in names:
            posix = PurePosixPath(name)
            if name != "LICENSE" and (not posix.parts or posix.parts[0] != "example"):
                raise SystemExit(f"Unexpected file in {path}: {name}")
            if "__pycache__" in posix.parts or posix.suffix.lower() in FORBIDDEN_EXAMPLE_SUFFIXES:
                raise SystemExit(f"Unexpected build artifact in {path}: {name}")
            if not archive.read(name):
                raise SystemExit(f"Empty file in {path}: {name}")
    missing = REQUIRED_EXAMPLE_FILES - set(names)
    if missing:
        raise SystemExit(f"Incomplete examples archive {path}: missing {sorted(missing)}")
    print(f"Verified {path.name}: {len(names)} files")


def verify(path):
    if path.name == EXAMPLES_ARCHIVE:
        verify_examples(path)
        return
    if path.name not in targets:
        raise SystemExit(f"Unexpected package: {path}")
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
    args = sys.argv[1:]
    if "--all" in args:
        packages = list(Path("packages").iterdir())
        expected_all = set(targets) | {EXAMPLES_ARCHIVE}
        if {p.name for p in packages} != expected_all:
            raise SystemExit(f"Expected the five release archives: {sorted(expected_all)}")
    elif args:
        packages = [Path(arg) for arg in args]
    else:
        packages = list(Path("packages").iterdir())
        if len(packages) != 1 or packages[0].name not in targets:
            raise SystemExit("Expected one platform archive")
    for package in packages:
        verify(package)
