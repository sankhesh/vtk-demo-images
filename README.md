# VTK WebGPU renders

Small VTK programs that render offscreen with VTK's WebGPU backend, the images they
produce, and the data manifest needed to reproduce them. The gallery is published with
GitHub Pages from `docs/`: <https://sankhesh.github.io/vtk-demo-images/>.

| Demo | What it shows | VTK revision |
|---|---|---|
| [`demos/pbr`](demos/pbr) | Physically based materials and image based lighting, on reference spheres and on CT and micro-CT isosurfaces | `pbr-coat-base-attenuation` at `73d35de849` |
| [`demos/deep-framebuffer`](demos/deep-framebuffer) | Deep framebuffer transparency compared with OpenGL weighted OIT and depth peeling | `webgpu-fix-squared-opacity` at `a26f0e4ec7` |
| [`demos/blood-flow`](demos/blood-flow) | Recreations of Figures 8 and 9 of Vilanova et al. (arXiv:1209.0999) with public CFD data | `pbr-coat-base-attenuation` at `73d35de849` |

None of these branches is in VTK master yet, so each demo records the revision its images
came from. The PBR and blood-flow programs build against one VTK tree; the deep framebuffer
captures need a Release build of their own branch with both OpenGL and WebGPU enabled.

## Layout

```
demos/<name>/        sources, CMake project and a render script for each demo
data/datasets.json   every input file: source URL, size, checksum, license and credit
data/fetch.py        downloads and verifies the inputs into the data root
site/                gallery content (gallery.json), page generator and stylesheet
docs/                the generated GitHub Pages site and the full-resolution renders
```

## Reproducing the images

The programs need a VTK build with `VTK_ENABLE_WEBGPU=ON` and a Dawn runtime. The render
scripts look for Dawn in `~/Projects/dawn/install/lib`; set `DAWN_LIB` to override.

```sh
python3 data/fetch.py
VTK_DIR=/path/to/vtk/build demos/pbr/render_all.sh
VTK_DIR=/path/to/vtk/build demos/blood-flow/render_all.sh
python3 demos/deep-framebuffer/render_all.py --vtk /path/to/other/vtk/build
python3 site/build.py
```

Each script configures its demo in `build/<demo>`, renders into `docs/renders/<demo>` and
can be pointed elsewhere with `OUT`. The deep framebuffer script also needs Pillow and NumPy.
`site/build.py` regenerates `docs/index.html` and the JPEG thumbnails. It uses only the Python
standard library and macOS `sips`.

## Data

The inputs are not stored in this repository. They total about 6.0 GB, the largest single
file is 5.6 GB, and all of them are third-party datasets with a canonical home: Zenodo, the
Vascular Model Repository, Open SciVis Datasets, LANL and VTK's own testing data. Linking to
those sources keeps the credit and license with the data and lets the checksums show that a
download matches what produced the images.

`data/fetch.py` downloads into `$VTK_DEMO_DATA`, which defaults to
`~/Data/SampleData/vtk-demos`, and skips files that already verify. See
[`data/README.md`](data/README.md) for the list of datasets and their terms.
