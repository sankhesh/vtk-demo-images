# Deep framebuffer transparency

The WebGPU renderer stores a list of fragments for every pixel and resolves the nearest
sixteen in depth order, so translucent surfaces composite correctly whatever order they are
drawn in. These programs render the gallery's comparisons of that deep framebuffer with
OpenGL weighted average OIT and depth peeling.

| Program | Scene |
|---|---|
| `render-scenes` | Boston Teapot, Bonsai and Engine CT scans as Gaussian-smoothed translucent isosurfaces |
| `render-impact` | Water, temperature and asteroid-material surfaces 12.00047 s into the LANL Deep Water Impact simulation |
| `render-depth-order` | Two translucent planes whose depths are swapped |

Each program takes the transparency method as an argument: `deep` for the WebGPU deep
framebuffer, `weighted` for OpenGL weighted average OIT or `peel` for OpenGL depth peeling.
`render-scenes` and `render-impact` also accept `blend`, ordinary WebGPU blending in draw
order. `presets.json` holds the isovalues, opacities, colors and camera settings for the CT
and impact scenes.

```sh
python3 data/fetch.py --demo deep-framebuffer
python3 demos/deep-framebuffer/render_all.py --vtk /path/to/vtk/build
```

`render_all.py` builds the programs in `build/deep-framebuffer`, captures the scenes and
composes the five images in `docs/renders/deep-framebuffer`. Captures are 3000 × 2400 with
2 × 2 samples averaged per pixel. Deep framebuffer captures are split into 15 × 15 tiles with
64 storage nodes per pixel; the script stops if a tile overflows its storage or if depth
peeling reports inactive. The script needs Pillow and NumPy, and it labels the comparisons
with the macOS Arial fonts (`FONT_DIR` overrides their location).

The images were rendered with VTK `webgpu-fix-squared-opacity` at
`a26f0e4ec7982b1ab9d4000839dee58b0f0ecd30`, a Release build with both OpenGL and WebGPU,
and a Release Dawn on Metal. Pass the Dawn install prefix with `--dawn` or `$DAWN`; it
defaults to `~/Projects/dawn/install-release`. The programs check that the Dawn library they
load is the one in that prefix.
