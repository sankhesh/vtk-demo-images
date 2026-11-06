#!/bin/sh
set -e

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
build="${BUILD:-$root/build/pbr}"
out="${OUT:-$root/docs/renders/pbr}"
export DYLD_LIBRARY_PATH="${DAWN_LIB:-$HOME/Projects/dawn/install/lib}${DYLD_LIBRARY_PATH:+:$DYLD_LIBRARY_PATH}"
mkdir -p "$out"

if [ ! -f "$build/build.ninja" ]; then
  cmake -S "$here" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DVTK_DIR="${VTK_DIR:?set VTK_DIR to a VTK build with RenderingWebGPU}"
fi
cmake --build "$build"

"$build/pbrshots" "$out"
"$build/medshots" "$out"
