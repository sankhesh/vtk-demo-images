# VTK WebGPU renders

Small VTK programs that render offscreen with VTK's WebGPU backend, the images they
produce, and the data manifest needed to reproduce them. The gallery is published with
GitHub Pages from `docs/`: <https://sankhesh.github.io/vtk-demo-images/>.

| Demo | What it shows | VTK revision |
|---|---|---|
| [`demos/pbr-vtk10`](demos/pbr-vtk10) | PBR article figures: simulation, tooth, textured helmet, human anatomy, studio IBL and translucent skin envelope | `94e2c96ccf571ed867b3efbe9c617476381a28c5`, Release |
| [`demos/pbr`](demos/pbr) | Physically based materials and image based lighting, on reference spheres and on CT and micro-CT isosurfaces | `pbr-coat-base-attenuation` at `73d35de849` |
| [`demos/deep-framebuffer`](demos/deep-framebuffer) | Deep framebuffer transparency compared with OpenGL weighted OIT and depth peeling | `webgpu-fix-squared-opacity` at `a26f0e4ec7` |
| [`demos/blood-flow`](demos/blood-flow) | Recreations of Figures 8 and 9 of Vilanova et al. (arXiv:1209.0999) with public CFD data | `pbr-coat-base-attenuation` at `73d35de849` |

Each demo records the source revision its images came from. The older PBR, blood-flow and
deep framebuffer captures preserve their branch snapshots; the PBR article figures use a
later Release build. Follow each demo's build instructions to reproduce its captures.

## Layout

```
demos/<name>/        sources, render scripts and capture provenance for each demo
data/datasets.json   every input file: source URL, size, checksum, license and credit
data/fetch.py        downloads and verifies the inputs into the data root
site/                gallery content (gallery.json), page generator and stylesheet
site/live/           the live viewer: scenes.json, ES modules, data preparation and vendoring
docs/                the generated GitHub Pages site and the full-resolution renders
docs/live/data/      web-sized meshes, textures and environments for the live viewer
docs/vendor/         the pinned VTK.wasm bundle and its JavaScript loader
```

## Reproducing the images

The programs need a VTK build with `VTK_ENABLE_WEBGPU=ON` and a Dawn runtime. The render
scripts look for Dawn in `~/Projects/dawn/install/lib`; set `DAWN_LIB` to override.

```sh
python3 data/fetch.py
VTK_DIR=/path/to/vtk/build demos/pbr/render_all.sh
VTK_DIR=/path/to/vtk/build demos/blood-flow/render_all.sh
python3 demos/deep-framebuffer/render_all.py --vtk /path/to/other/vtk/build
python3 demos/pbr-vtk10/render_all.py --vtk /path/to/python-enabled/vtk/build
python3 site/build.py
```

Each script configures its demo in `build/<demo>`, renders into `docs/renders/<demo>` and
can be pointed elsewhere with `OUT`. The deep framebuffer script also needs Pillow and NumPy;
the PBR article scripts need Pillow, NumPy and nibabel in `vtkpython`'s Python environment.
`site/build.py` regenerates `docs/index.html` and the JPEG thumbnails. It uses only the Python
standard library and macOS `sips`.

## Live viewer

The top of the page renders seven of the scenes in the browser with
[VTK.wasm](https://kitware.github.io/vtk-wasm/) and its WebGPU backend: the textured flight
helmet, the magnetic reconnection isosurface, the tooth, the Boston teapot, engine and bonsai
scans, and the TotalSegmentator anatomy. Each scene exposes the material, lighting and
transparency settings the native renders vary, and the three CT scans open in a split view
that compares blending in draw order with the deep framebuffer. Four more scenes ray cast
volumes with VTK's WebGPU volume mapper: the head and neck CTA that VolView opens, with
VolView's CT presets, the anatomy CT colored by its organ labels, the CT with the heart and
aorta as overlapping volumes, and the reconnection field with a two-dimensional transfer
function.

It needs a browser with WebGPU and JavaScript Promise Integration (JSPI), such as Chrome or
Edge 137 or later. Without WebGPU, VTK.wasm falls back to WebGL 2, where the deep framebuffer
and PBR debug views are unavailable and the transparent scenes use weighted OIT. The VTK.wasm
build needs JSPI on either backend, so browsers without it show the published renders instead.

The HDR environments are 32-bit float textures, and many phone GPUs cannot filter those:
WebGPU's `float32-filterable` feature and WebGL's `OES_texture_float_linear` are both optional.
On those devices the viewer uploads an 8-bit sRGB copy at half resolution and spreads the light
above 1.0 into the surrounding pixels instead of clipping it, which keeps the image-based
lighting close to the HDR original, with softer reflections.

While a volume scene is turning or a control is being dragged, the WebGPU mapper takes adaptive
steps, which keeps the frame rate up but leaves faint rings on steep transfer functions. When
the view comes to rest the viewer draws it once more at a fixed half-voxel step from a jittered
start, which has no rings. If moving frames still come slower than 20 a second, it lengthens
both steps and shortens them again when there is room.

The volume scenes are lit by VTK's volumetric scattering, in which every sample is lit by what
reaches it from the lights through the volumes, so they shadow themselves and each other. Each
scene has a slider for the mapper's `VolumetricScatteringBlending` and one that swings the key
light. The WebGL 2 fallback shades from gradients only.

The viewer loads VTK.wasm from `docs/vendor/` rather than from a CDN. No published bundle has
the WebGPU volume mapper yet, so the vendored one is a local build of VTK master with the volume
rendering changes proposed for VTK, including volumetric scattering, and one more that lets the
volume mapper draw on GPUs without `float32-filterable`. `site/live/vendor.py` records what it was built from and its
checksum, and packages a rebuild with `--pack`. Published nightlies sit at a URL that is
overwritten every day, so a future one will be pinned by checksum the same way. The browser
meshes are reduced versions of the native inputs, prepared with a Python-enabled VTK build that
has NumPy:

```sh
python3 -I site/live/vendor.py
/path/to/vtk/build/bin/vtkpython site/live/prepare.py
python3 site/build.py
python3 -m http.server -d docs 8000
```

`prepare.py` reads the same `$VTK_DEMO_DATA` inputs as the demos and writes VTK XML PolyData
with zlib compression, JPEG material textures, RGBE environment maps and gzip-compressed 8- and
16-bit volumes, plus `docs/live/data/manifest.json` with their sizes, triangle counts and grids. `site/live/scenes.json`
holds the captions, cameras, materials and controls.

The viewer is plain JavaScript with JSDoc types, so the site needs no build step. To type check
it with TypeScript, run `npm install` once and then `npm run check`. The check generates
declarations for the vendored VTK.wasm bundle with `vtk-wasm gen-types`, so VTK calls are checked
against the build the page loads. `site/live/config.d.ts` describes `scenes.json`, and
`site/live/vtk-overloads.d.ts` adds the VTK overloads the generator leaves out.

## Data

The inputs are not stored in this repository. They total about 6.7 GB, the largest single
file is 5.6 GB, and all of them are third-party datasets with a canonical home: Zenodo, the
Vascular Model Repository, Open SciVis Datasets, LANL and VTK's own testing data. Linking to
those sources keeps the credit and license with the data and lets the checksums show that a
download matches what produced the images.

`data/fetch.py` downloads into `$VTK_DEMO_DATA`, which defaults to
`~/Data/SampleData/vtk-demos`, and skips files that already verify. See
[`data/README.md`](data/README.md) for the list of datasets and their terms.

## License

The code in this repository is licensed under the [Apache License 2.0](LICENSE). The datasets
listed in `data/README.md` and the vendored VTK.wasm runtime in `docs/vendor/` keep their own
licenses.
