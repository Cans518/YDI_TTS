#!/usr/bin/env bash
set -euo pipefail
# The single Vite bundle runs locally. WebKit restricts module requests on file URLs.
node -e 'const fs=require("fs"); for (const file of fs.globSync("frontend/dist/assets/*.js")) { const js=fs.readFileSync(file,"utf8").replaceAll("import.meta.url","document.baseURI"); new (require("vm").Script)(js); fs.writeFileSync(file,js) }'
node -e 'const fs=require("fs"), p="frontend/dist/index.html"; fs.writeFileSync(p,fs.readFileSync(p,"utf8").replaceAll(" crossorigin","").replace("type=\"module\"","defer"))'
if [[ $(uname) == Linux ]]; then
  sudo apt-get update
  sudo apt-get install -y libwebkit2gtk-4.1-dev ninja-build xvfb g++-14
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
  for arg in --mock --demo-state=connected; do
    status=0
    "$@" "$arg" || status=$?
    test "$status" = 2
  done
  "$@" --smoke-test
}
if [[ $(uname) == Linux ]]; then
  check_app xvfb-run -a build/stage/YDI_TTS
  tar czf packages/YDI_TTS-Linux-x86_64.tar.gz -C build/stage .
else
  codesign --force --deep --sign - build/stage/YDI_TTS.app
  check_app build/stage/YDI_TTS.app/Contents/MacOS/YDI_TTS
  ditto -c -k --keepParent build/stage/YDI_TTS.app "packages/YDI_TTS-macOS-$(uname -m).zip"
fi
