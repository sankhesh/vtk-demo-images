# Data

`datasets.json` lists every file the demos read, with its source URL, size and checksum,
and the dataset's license and credit. `fetch.py` downloads them into the data root and
verifies them:

```sh
python3 data/fetch.py                        # everything, about 6.0 GB
python3 data/fetch.py --demo deep-framebuffer
python3 data/fetch.py --verify               # check without downloading
```

The data root is `--root`, then `$VTK_DEMO_DATA`, then `~/Data/SampleData/vtk-demos`. Each
demo reads from its own subdirectory: `blood-flow/`, `deep-framebuffer/` and `vtk-testing/`.

| Dataset | Demo | Size | Terms |
|---|---|---|---|
| [Vascular Model Repository](https://www.vascularmodel.com) case `0012_H_AO_H` | blood-flow | 5.6 GB | VMR terms: keep the copyright notice and acknowledge the repository |
| [Zenodo 15468921](https://doi.org/10.5281/zenodo.15468921), `direct.zip` | blood-flow | 175 MB | CC BY 4.0 |
| [Open SciVis Datasets](https://klacansky.com/open-scivis-datasets/): Boston Teapot, Bonsai, Engine | deep-framebuffer | 37 MB | See the Open SciVis page |
| [LANL Deep Water Impact](https://oceans11.lanl.gov/deepwaterimpact/), run yA31 at 12.00047 s | deep-framebuffer | 162 MB | LA-UR-17-21595 |
| VTK testing data (CT head, tooth, MR head, dragon, textures, environments) | pbr | 54 MB | Distributed with VTK |

Some sources publish checksums: Zenodo gives MD5, Open SciVis gives SHA-512 and VTK's
content links give SHA-512. For the others, the manifest records hashes computed from the
files that produced the images. The VMR files are extracted from the repository's archives
with HTTP range requests, so only the needed members are downloaded. The VTK files are
fetched by hash from `data.kitware.com`, the same store VTK's `ExternalData` uses.

The Open SciVis URLs follow the site's naming pattern but couldn't be reached from the
machine that wrote this manifest. If a download fails, get the file from the dataset page;
the SHA-512 check still applies.

The blood-flow demo also writes a 1.5 GB velocity cache under
`blood-flow/vmr/0012_H_AO_H/prepared/` the first time it runs. The cache is derived from the
5.6 GB result, so it isn't in the manifest.
