# Blood flow with VTK's WebGPU backend

These images recreate Figures 8 and 9 of Vilanova et al., "Visual Exploration of Simulated and
Measured Blood Flow" ([arXiv:1209.0999](https://arxiv.org/html/1209.0999v1)), with public data.
VTK's WebGPU backend renders every image offscreen at 2560×1440 with 8× MSAA. The images in
`docs/renders/blood-flow` come from VTK `pbr-coat-base-attenuation` at `73d35de849`, in a
Debug build, with this demo built in Release.

The paper doesn't publish its data. Figure 8 shows a cerebral aneurysm CFD case by Gasteiger et
al., and Figure 9 shows 4D PC-MRI of the heart by van Pelt et al. Public datasets of the same kind
stand in for both:

| Figure | Dataset | What it holds | License |
|---|---|---|---|
| 8 | [Zenodo 15468921](https://zenodo.org/records/15468921), `direct.zip`, sample A | Cerebral aneurysm CFD on a 0.2 mm grid: velocity, pressure, volume fraction, 12 phases, wall shear stress | CC BY 4.0 |
| 9 | [Vascular Model Repository](https://www.vascularmodel.com) `0012_H_AO_H` | Healthy 26-year-old aorta, rigid-wall CFD on 3.27M tetrahedra, 201 steps over one 0.937 s cycle, MR angiogram | VMR terms (attribution; `LICENSE` is fetched with the data) |

Figure 9 uses CFD, not measured MRI, because no adult 4D flow MRI dataset was openly available
in a usable form. The OSU set on Zenodo is raw undersampled k-space.

## Images

| File | Recreates | Technique |
|---|---|---|
| `aneurysm-flowlens-lic.png` | Fig. 8a | View-aligned lens. LIC of vorticity on a probe plane inside it, outlined streamline tubes outside |
| `aneurysm-flowlens-pressure.png` | Fig. 8b | Same lens on the outflow vessel, with nested translucent pressure isosurfaces |
| `aneurysm-streamlines.png` | — | 650 seeds as PBR tubes under a glass wall, on a dark studio background |
| `aneurysm-wall-shear.png` | — | Time-averaged wall shear stress on the sac, with the rest of the vessel in glass |
| `aorta-pathlines.png` | Fig. 9a | Pathlines released from the aortic root over systole, with outlined tubes, an MR angiogram MIP backdrop and a seed probe |
| `aorta-pathlines-halos.png` | Fig. 9a inset | Split view: plain tubes on the left, outlined tubes on the right |
| `aorta-pathsurfaces.png` | Fig. 9b | Two nested path surfaces seeded on rings at the root, with stripes along the seed index to show the twist |
| `aorta-particles.png` | Fig. 9c | Particles released continuously from the root, shown mid-systole as PBR spheres with speed trails |

Coloring: speed is blue to red (Fig. 8, in m/s) or dark red to pale yellow (Fig. 9, 0 to 110
cm/s). Pressure is white to red, and wall shear stress runs from 0 to 6.9 Pa. The images carry
no legends, so put these ranges in the slide captions.

## Build and run

```sh
python3 data/fetch.py --demo blood-flow
VTK_DIR=/path/to/vtk/build demos/blood-flow/render_all.sh
```

The VMR archives are read with HTTP range requests, so only the needed files are extracted,
but the aorta result is still a 5.6 GB `.vtu`. The first run of `render_all.sh` converts it
with `prepare_aorta` into `prepared/mesh.vtu` plus a 1.5 GB float32 velocity cache. After that,
the full set renders in about a minute.

The pathlines use RK4 integration through the tetrahedral mesh, with linear interpolation between
saved steps. Each worker thread keeps a cell hint, and `vtkStaticCellLocator` serves as the
fallback. `vtkStreamTracer` traces the aneurysm streamlines. The LIC runs on the CPU and is
applied to the probe plane as a texture.

## WebGPU backend notes from this work

- `vtkWebGPUCellToPrimitiveConverter` uploads verts, lines and polys but not strips. Any
  `vtkTubeFilter` output disappears without a warning. These programs run `vtkTriangleFilter` after
  every tube filter.
- The backend has no volume mapper, so the Figure 9 context is a textured MIP plane rather than
  the paper's volume rendering.
- Translucent walls, pressure shells and path surfaces rely on the renderer's default deep
  framebuffer transparency, with no sorting on the application side.
- `RenderLinesAsTubes`, PBR clear coat, image-based lighting, front-face culling (used for the
  outlines), `vtkGlyph3DMapper` and multiple viewports all worked as expected.
