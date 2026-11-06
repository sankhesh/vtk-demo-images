#!/bin/sh
set -e

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
build="${BUILD:-$root/build/blood-flow}"
data="${VTK_DEMO_DATA:-$HOME/Data/SampleData/vtk-demos}/blood-flow"
out="${OUT:-$root/docs/renders/blood-flow}"
export DYLD_LIBRARY_PATH="${DAWN_LIB:-$HOME/Projects/dawn/install/lib}${DYLD_LIBRARY_PATH:+:$DYLD_LIBRARY_PATH}"
mkdir -p "$out"

if [ ! -f "$build/build.ninja" ]; then
  cmake -S "$here" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DVTK_DIR="${VTK_DIR:?set VTK_DIR to a VTK build with RenderingWebGPU}"
fi
cmake --build "$build"

if [ ! -f "$data/vmr/0012_H_AO_H/prepared/velocity.f32" ]; then
  mkdir -p "$data/vmr/0012_H_AO_H/prepared"
  "$build/prepare_aorta" "$data/vmr/0012_H_AO_H/0012_H_AO_H_3D_RIGID.vtu" "$data/vmr/0012_H_AO_H/prepared"
fi

aneurysm() { "$build/aneurysm" "$data" "$out" "$@"; }
aorta() { "$build/aorta" "$data" "$out" "$@"; }

aneurysm lic sampleA 12 0.3 1 0.15 0 0 1 0.82 0 0 0 0 0 0 2.3
aneurysm pressure sampleA 12 0.3 1 0.15 0 0 1 0.82 0 0 0 5.3 -1.2 -2.4 2.0
aneurysm hero sampleA 12 0.3 1 0.15 0 0 1 0.8
aneurysm wss sampleA 12 0.3 1 0.15 0 0 1 0.66 0 -0.6 0.8

aorta pathlines 1 0.25 0 0 0 1 0.66 0 0.8 4.5
aorta halos 1 0.25 0 0 0 1 0.26 0 2.6 3.6
aorta surfaces 1 0.25 0 0 0 1 0.36 0 2.2 4.2 -0.09 0.085
aorta particles 1 0.25 0 0 0 1 0.52 0 0.8 4.8 0.08
