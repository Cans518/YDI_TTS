#!/usr/bin/env bash
set -euo pipefail
if [[ $(uname) == Linux ]]; then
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
check_app() {
  "$@" --version
  for arg in --mock --demo-state=connected; do
    status=0
    "$@" "$arg" || status=$?
    test "$status" = 2
  done
  "$@" --smoke-test
}
if [[ $(uname) == Linux ]]; then
  strip --strip-unneeded build/stage/YDI_TTS
  check_app xvfb-run -a dbus-run-session -- env LIBGL_ALWAYS_SOFTWARE=1 build/stage/YDI_TTS
  tar cf - -C build/stage . | gzip -9 > packages/YDI_TTS-Linux-x86_64.tar.gz
else
  strip -x build/stage/YDI_TTS.app/Contents/MacOS/YDI_TTS
  codesign --force --deep --sign - build/stage/YDI_TTS.app
  check_app build/stage/YDI_TTS.app/Contents/MacOS/YDI_TTS
  (cd build/stage && zip -9 -ry "../../packages/YDI_TTS-macOS-$(uname -m).zip" YDI_TTS.app)
fi
