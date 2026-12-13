#!/usr/bin/env bash
set -euo pipefail
platform=$(uname -s)
if [[ $platform == Linux ]]; then
  sudo apt-get update
  sudo apt-get install -y libgtk-4-dev libadwaita-1-dev libjson-glib-dev libwebkitgtk-6.0-dev \
    libx11-dev pkg-config ninja-build xvfb xauth g++-14 fonts-noto-cjk dbus-x11
  export CC=gcc-14 CXX=g++-14
else
  export MACOSX_DEPLOYMENT_TARGET=14.0
fi
cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_INSTALLATION_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build/native --parallel 3
ctest --test-dir build/native --output-on-failure
cmake --install build/native --prefix "$PWD/build/stage"
mkdir -p packages
run_timed() {
  if [[ $platform == Linux ]]; then
    timeout --kill-after=5s 60s "$@"
  else
    python3 - "$@" <<'PY'
import subprocess
import sys

try:
    sys.exit(subprocess.run(sys.argv[1:], timeout=60).returncode)
except subprocess.TimeoutExpired:
    print(f"Application check timed out: {sys.argv[-1]}", file=sys.stderr)
    sys.exit(124)
PY
  fi
}

check_app() {
  local arg expected status
  for arg in --version --mock --demo-state=connected --smoke-test; do
    case $arg in
      --mock|--demo-state=connected) expected=2 ;;
      *) expected=0 ;;
    esac
    status=0
    run_timed "$@" "$arg" || status=$?
    if [[ $status != "$expected" ]]; then
      printf 'Application check %s returned %s (expected %s)\n' "$arg" "$status" "$expected" >&2
      return 1
    fi
  done
}
if [[ $platform == Linux ]]; then
  strip --strip-unneeded build/stage/YDI_TTS
  check_app xvfb-run -a dbus-run-session -- env GDK_BACKEND=x11 GSK_RENDERER=cairo LIBGL_ALWAYS_SOFTWARE=1 GTK_A11Y=none WEBKIT_DISABLE_DMABUF_RENDERER=1 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 build/stage/YDI_TTS
  tar cf - -C build/stage . | gzip -9 > packages/YDI_TTS-Linux-x86_64.tar.gz
else
  strip -x build/stage/YDI_TTS.app/Contents/MacOS/YDI_TTS
  codesign --force --deep --sign - build/stage/YDI_TTS.app
  check_app build/stage/YDI_TTS.app/Contents/MacOS/YDI_TTS
  (cd build/stage && zip -9 -ry "../../packages/YDI_TTS-macOS-$(uname -m).zip" YDI_TTS.app)
fi
