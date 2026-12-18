# Data

`datasets.json` lists every file the demos read, with its source URL, size and checksum,
and the dataset's license and credit. `fetch.py` downloads them into the data root and
verifies them:

```sh
python3 data/fetch.py                        # everything, about 6.8 GB
python3 data/fetch.py --demo deep-framebuffer
python3 data/fetch.py --demo pbr-vtk10         # PBR article inputs, about 660 MB
python3 data/fetch.py --demo live              # the live viewer's head CT, 89 MB
python3 data/fetch.py --verify               # check without downloading
```

The data root is `--root`, then `$VTK_DEMO_DATA`, then `~/Data/SampleData/vtk-demos`. Each
demo reads from its own subdirectory: `blood-flow/`, `deep-framebuffer/`, `pbr-vtk10/`
and shared `vtk-testing/` fixtures. The live viewer's scenes reuse those inputs and add
`live/`.

| Dataset | Demo | Size | Terms |
|---|---|---|---|
| [Vascular Model Repository](https://www.vascularmodel.com) case `0012_H_AO_H` | blood-flow | 5.6 GB | VMR terms: keep the copyright notice and acknowledge the repository |
| [Zenodo 15468921](https://doi.org/10.5281/zenodo.15468921), `direct.zip` | blood-flow | 175 MB | CC BY 4.0 |
| [Open SciVis Datasets](https://klacansky.com/open-scivis-datasets/): Boston Teapot, Bonsai, Engine | deep-framebuffer | 37 MB | See the Open SciVis page |
| [LANL Deep Water Impact](https://oceans11.lanl.gov/deepwaterimpact/), run yA31 at 12.00047 s | deep-framebuffer | 162 MB | LA-UR-17-21595 |
| VTK testing data (CT head, tooth, MR head, dragon, textures, environments) | pbr | 54 MB | Distributed with VTK |
| [FlightHelmet](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/e124e8d8d7330a5372bc2b4d00d39a4a9d7997ea/Models/FlightHelmet) model and textures, by Gary Hsu | pbr-vtk10 | 48 MB | CC0 |
| [Studio Small 09](https://polyhaven.com/a/studio_small_09) by Sergej Majboroda and [White Studio 01](https://polyhaven.com/a/white_studio_01) by Grzegorz Wronkowski | pbr-vtk10 | 12 MB | CC0 |
| [Magnetic reconnection](https://klacansky.com/open-scivis-datasets/magnetic_reconnection/) scalar grid; Daughton, Geveci, Guo et al. | pbr-vtk10 | 537 MB | Provider gives attribution; no explicit license listed |
| [TotalSegmentator 2.0.1](https://zenodo.org/records/10047263), case s0011 CT and 71 supplied masks; Wasserthal et al. | pbr-vtk10 | 58 MB | CC BY 4.0 |
| CTA Head and Neck, Kitware's sample scan for [VolView](https://volview.kitware.app/) | live | 89 MB | No explicit license listed |

The `pbr-vtk10` selection also includes the shared VTK tooth and outdoor HDR fixtures
(4.7 MB). Those files are listed in both demo profiles but downloaded only once.

Some sources publish checksums: Zenodo gives MD5, Open SciVis gives SHA-512, and VTK's
content links and data.kitware.com give SHA-512. For the others, the manifest records hashes computed from the
files that produced the images. The VMR files are extracted from the repository's archives
with HTTP range requests, as are the TotalSegmentator CT and masks, so only the needed
members are downloaded. The VTK files are
fetched by hash from `data.kitware.com`, the same store VTK's `ExternalData` uses.

The Open SciVis URLs follow the site's naming pattern but couldn't be reached from the
machine that wrote this manifest. If a download fails, get the file from the dataset page;
the SHA-512 check still applies.

The blood-flow demo also writes a 1.5 GB velocity cache under
`blood-flow/vmr/0012_H_AO_H/prepared/` the first time it runs. The cache is derived from the
5.6 GB result, so it isn't in the manifest.

The PBR article scripts write about 0.9 GB of derived NumPy grids under
`pbr-vtk10/prepared/`. These preserve the original simulation values and combine the
supplied anatomy masks on their original grid. They are regenerated from verified inputs
and are not stored in this repository.
