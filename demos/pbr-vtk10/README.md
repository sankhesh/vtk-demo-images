# PBR article figures

Twelve figures and 24 native captures show VTK's WebGPU surface PBR on a magnetic
reconnection isosurface, a CT-derived tooth, a textured flight helmet and human anatomy.
The gallery includes roughness, clear coat, anisotropy, material textures, HDR image based
lighting, debug views and a matched-camera OpenGL comparison.

The two portrait renders use the same TotalSegmentator anatomy with natural tissue colors,
assigned surface materials and White Studio 01 lighting. The second adds a translucent
CT-derived body envelope. These are surface renders, including the CT-derived examples.

## Reproduce

Use a Release VTK build with Python wrapping, WebGPU and OpenGL enabled. The published
captures use VTK commit `94e2c96ccf571ed867b3efbe9c617476381a28c5` on Apple M4 Pro / Metal.
`captures.json` records the original PNG checksums, cameras and material settings. The
scripts here retain the original scene construction with repository-relative data and
output configuration.

Install NumPy, Pillow and nibabel for the Python version used by `vtkpython`, or expose an
existing matching environment through `PYTHONPATH`. The runner itself uses the standard
library. Fetch the external inputs from the repository root, then render:

```sh
python3 data/fetch.py --demo pbr-vtk10
export VTK_WEBGPU_LIBRARY=/path/to/dawn/lib/libwebgpu_dawn.dylib
python3 demos/pbr-vtk10/render_all.py --vtk /path/to/vtk/build \
  --source-commit 94e2c96ccf571ed867b3efbe9c617476381a28c5
python3 site/build.py
```

Set `--source-commit` to the revision of **your** build; omit it when unknown. On Linux or
Windows, select the corresponding Dawn shared library. `DAWN_LIB` can instead name the
directory containing that library. `VTK_DIR`, `VTK_DEMO_DATA` and `OUT` are also accepted.
For figure labels on other systems, set `VTK_DEMO_FONT` to an Arial-compatible TrueType
font. The published layouts use macOS Arial; label rasterization can vary with the
Pillow and font libraries. All 24 native PNGs reproduced byte for byte in the local
Release-build verification after importing the scripts.

```sh
# Preview all scenes without replacing the published figures.
python3 demos/pbr-vtk10/render_all.py --vtk /path/to/vtk/build --quick
# Render just the WebGPU tooth captures to a separate directory.
python3 demos/pbr-vtk10/render_all.py --vtk /path/to/vtk/build \
  --scenes tooth --backend webgpu --out build/tooth-preview
```

The runner verifies all inputs, prepares the scalar and anatomy grids, checks the ambient
visibility helper, renders the selected scenes, and assembles the figures when all native
inputs are available. OpenGL renders only the helmet comparison, using the recorded
WebGPU camera. Quick and full-resolution captures use separate staging directories.

Full renders go to `docs/renders/pbr-vtk10/`, including the unmodified native PNGs in
`native/`. Quick previews default to `build/pbr-vtk10/preview/`. Runtime manifests, capture
metadata and layout proofs stay under `build/pbr-vtk10/`; prepared data stays outside the
repository under `$VTK_DEMO_DATA/pbr-vtk10/prepared/`.

## Scripts and display choices

- `prepare.py` verifies the manifest and preserves the original simulation and CT grids.
- `render_pbr.py` renders the simulation, tooth and helmet comparisons. The small glTF
  reader handles this asset's opaque triangle primitives; it is not a general glTF loader.
- `render_human_body.py` extracts supplied anatomical masks, makes a posterior cutaway
  for the skeleton and lungs, and compares direct lights, IBL and IBL debug views.
- `render_tissue_torso.py` renders the portraits with explicit refractive indices, color,
  roughness and coat settings. It bakes approximate mutual ambient occlusion from the
  supplied anatomy into the ORM texture, excluding the skin envelope.
- `check_ambient_visibility.py` checks occluder direction, self-label exclusion, binary
  opening and constant-radiance preservation in the backdrop blur.
- `compose.py` assembles the labeled figures from the native captures. The two portraits
  are copied without changing their pixels.

The medical presets in `presets/` record the material assumptions and optical references.
RGB colors, roughness, coat coverage and most refractive indices are assigned appearance
settings. The CT masks do not contain measured tissue optics. The skin envelope uses alpha
blending with opacity 0.18, front-face rendering and a fade at the scan limits; it does not
model physical skin transmission, refraction or subsurface scattering. It uses the WebGPU
deep framebuffer for transparency. Helmet lenses are treated as opaque; glTF transmission
is not applied.

## Data and credit

All inputs are external references in [`data/datasets.json`](../../data/datasets.json).
They total about 660 MB for this demo; no CT, mask, HDR or mesh inputs are stored here.

- Magnetic reconnection: Bill Daughton (LANL), Berk Geveci (Kitware), and
  [Guo et al., 2014](https://doi.org/10.1103/PhysRevLett.113.155005), via Open SciVis Datasets.
  The provider does not identify scalar units or an explicit data license.
- Tooth and Spiaggia di Mondello HDR: VTK testing data. Isosurfaces at intensities 550 and
  1050 are display regions, rather than supplied tissue labels.
- FlightHelmet: Gary Hsu / Khronos glTF Sample Assets, CC0, pinned asset revision
  `e124e8d8d7330a5372bc2b4d00d39a4a9d7997ea`.
- Studio Small 09: Sergej Majboroda / Poly Haven, CC0. White Studio 01:
  Grzegorz Wronkowski / Poly Haven, CC0.
- Human anatomy: TotalSegmentator 2.0.1, case s0011, CC BY 4.0.
  [Wasserthal et al., Radiology: Artificial Intelligence, 2023](https://doi.org/10.1148/ryai.230024).
  This is a torso scan, with proximal limbs within its supplied extent. Mask permutation
  and flips preserve the original 1.5 mm grid; extracted display meshes are smoothed.
