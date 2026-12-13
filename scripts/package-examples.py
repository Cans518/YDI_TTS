"""Package the standalone example/ directory and LICENSE into YDI_TTS-Examples.zip."""
from pathlib import Path, PurePosixPath
import subprocess
import sys
import zipfile


def tracked_example_files(root):
    result = subprocess.run(
        ["git", "-C", str(root), "ls-files", "-z", "--", "LICENSE", "example"],
        check=True,
        capture_output=True,
    )
    return sorted(
        entry.decode("utf-8")
        for entry in result.stdout.split(b"\0")
        if entry
    )


def build_archive(output_path, root):
    files = tracked_example_files(root)
    if "LICENSE" not in files or not any(name.startswith("example/") for name in files):
        raise SystemExit("Expected tracked LICENSE and example/ files")
    output = Path(output_path)
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for rel in files:
            source = root / rel
            if not source.is_file():
                raise SystemExit(f"Missing file: {rel}")
            info = zipfile.ZipInfo(str(PurePosixPath(rel)), date_time=(2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = (0o100644 & 0xFFFF) << 16
            archive.writestr(info, source.read_bytes(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    print(f"Packaged {output.name} ({len(files)} files, {output.stat().st_size} bytes)")


if __name__ == "__main__":
    destination = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("packages/YDI_TTS-Examples.zip")
    build_archive(destination, Path(__file__).resolve().parent.parent)
