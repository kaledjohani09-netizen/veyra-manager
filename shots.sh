#!/usr/bin/env bash
# The app used on the PC by a made-up controller, on the service that test.sh built: pictures in app/out/shots.
# Run build.sh and test.sh first: the kit and the service come from them.
set -euo pipefail
export MSYS_NO_PATHCONV=1
cd "$(dirname "$0")"
root="$(pwd -W 2>/dev/null || pwd)"
mkdir -p "${SHOTS:-out/shots}" "${SHOTS:-out/shots}-console"
docker run --rm --platform linux/amd64 -v "$root/tests:/tests:ro" -v "$root/${SHOTS:-out/shots}-console:/console" veyra-manager-test \
  bash -c "python3 /tests/shots_console.py /tmp/fotos ${USERS:-3} && rm -rf /console/* && cp -r /tmp/t /tmp/fotos /console/"
docker run --rm --platform linux/amd64 -v veyra-manager-kit:/kit:ro -v veyra-manager-ccache:/root/.cache/ccache \
  -v "$root/src:/app:ro" -v "$root/host:/host:ro" -v "$root/tests:/tests:ro" -v "$root/assets:/assets:ro" -v "$root/${SHOTS:-out/shots}-console:/console:ro" -v "$root/out/pc:/pc:ro" -v "$root/${SHOTS:-out/shots}:/shots" \
  veyra-manager-app bash -euo pipefail -c '
  export K=/kit/hui; mkdir -p /tmp/o
  compile() {
    local o=/tmp/o/$(echo "$1" | tr / _).o
    if [[ $1 == *.c ]]; then ccache clang -std=c11 -O2 -w -I"$K/src" -c "$1" -o "$o"
    else ccache clang++ -std=c++20 -O2 -Wall -Wextra -DGL_GLEXT_PROTOTYPES=1 -I/app -I"$K/src" -I"$K/host" -I"$K" -c "$1" -o "$o"; fi
  }
  export -f compile
  { find "$K"/src/{audio,core,gfx,ui,third_party} \( -name "*.cpp" -o -name "*.c" \) ! -path "*/third_party/mbedtls/*"
    ls /app/screen/*.cpp /app/manager/*.cpp /app/themes/*.cpp /app/qr/*.c /host/shots.cpp "$K/host/platform_host.cpp"; } | xargs -P "$(nproc)" -I{} bash -c "compile {}"
  clang++ /tmp/o/*.o -o /tmp/shots -lEGL -lGL -lpthread
  cp -r /console/t /tmp/t
  MESA_GL_VERSION_OVERRIDE=4.6 MESA_GLSL_VERSION_OVERRIDE=460 EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe \
    /tmp/shots "$K/assets/fonts" /assets /console/fotos /shots /pc/servico-shots'
