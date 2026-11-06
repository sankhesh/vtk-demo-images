# Physically based materials

Two programs exercise the WebGPU port of VTK's PBR shading model. `pbrshots` renders
reference scenes for materials, clear coat, anisotropy, textures and environment lighting.
`medshots` applies the same materials to isosurfaces of the CT head, the micro-CT tooth and
the MR head from VTK's testing data. Both write 8× MSAA PNGs offscreen.

```sh
python3 data/fetch.py --demo pbr
VTK_DIR=/path/to/vtk/build demos/pbr/render_all.sh
```

The images in `docs/renders/pbr` come from `vtk-worktree2` on `pbr-coat-base-attenuation`
at `73d35de849`, in a Debug build of VTK with Dawn on Metal. That branch includes the clear
coat base attenuation fix, which changes `pbr-clear-coat.png` from earlier renders.

Each program takes the output directory as its first argument and an optional shot name as
its second: `grid`, `coat`, `aniso`, `texture`, `dragon` or `hdr` for `pbrshots`, and
`ivory`, `bronze`, `sweep`, `tooth`, `skin`, `cutaway` or `split` for `medshots`. Inputs are
read from `$VTK_DEMO_DATA/vtk-testing/`.
