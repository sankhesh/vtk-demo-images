"""Vendor the pinned VTK.wasm runtime into docs/vendor and verify its checksums.

No published VTK.wasm bundle has the WebGPU volume mapper yet, so the pinned bundle is a local
build: VTK master at BUNDLE["build"]["base"] with the topics and patches listed there, built
with `cmake --workflow --preset wasm32` and packaged by this script's --pack option. Packing the
same build reproduces the checksum, but a rebuild may not, so update the checksum deliberately
and test the viewer. Once a published bundle has the mapper, pin it with a "url" again: published
nightlies sit at a moving URL that is overwritten, and the checksum keeps the vendored one fixed.
"""
import argparse
import gzip
import hashlib
import io
import tarfile
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
DOCS = HERE.parents[1] / "docs"

BUNDLE = {
    "version": "9.7.20261215",
    "sha256": "c04989d2b0d655f176eea586908161d46c0d4887da177dbdebdc70939854484a",
    "target": "vendor/vtk-wasm/9.7.20261215-volume-3/vtk-wasm32-emscripten.tar.gz",
    # The topics are under review for VTK; their commits are on https://gitlab.kitware.com/sankhesh/vtk.
    "build": {
        "base": "920db1c975",
        "topics": {
            "wasm-webgpu-volume-mapper": "1b56c4d7d0",
            "volume-shaders-glsl-es": "486b52ef7c",
            "volume-property-color-serialization": "caf919c535",
            # Volumetric scattering, on top of the Slang shader topics it is stacked on. The
            # build has VTK_USE_SLANG off, so it runs the WGSL ray caster.
            "webgpu-volume-scattering": "746a31c0ab",
        },
        # Not a topic yet: the WebGPU volume mapper binds its float brick pools unfiltered and
        # interpolates them in the shader on GPUs without float32-filterable. Without it no
        # volume draws on those GPUs, which include most phones.
        "patches": ["site/live/patches/vtk-volume-float-pools-unfilterable.patch"],
    },
}
LOADER = {
    "version": "3.0.6",
    "url": "https://registry.npmjs.org/@kitware/vtk-wasm/-/vtk-wasm-3.0.6.tgz",
    "sha256": "7a9f5b872350376f16892e5923ac5c5b11e17bd818a15b31c308db2fce04721e",
    "target": "vendor/vtk-wasm-js/3.0.6",
    "members": {
        "package/dist/esm/index.mjs": "index.mjs",
        "package/dist/esm/runtime-BYwkDzY4.mjs": "runtime-BYwkDzY4.mjs",
        "package/LICENSE": "LICENSE",
    },
}


def sha256(payload):
    return hashlib.sha256(payload).hexdigest()


def download(url, digest):
    with urllib.request.urlopen(url) as response:
        payload = response.read()
    if sha256(payload) != digest:
        raise SystemExit(f"{url}\n  expected {digest}\n  received {sha256(payload)}\n"
                         "The upstream file changed; see the note at the top of this script.")
    return payload


def pack(build):
    """Lay out a VTK.wasm build like the published tarball.

    The loader's untar worker rejects what macOS tar writes (pax headers, AppleDouble files,
    large user ids), so write a plain GNU tar owned by root with fixed timestamps.
    """
    def clean(info):
        info.uid = info.gid = 0
        info.uname = info.gname = "root"
        info.mtime = 0
        info.pax_headers = {}
        return info

    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode="w", format=tarfile.GNU_FORMAT) as tar:
        for name in ["vtkWebAssembly.mjs", "vtkWebAssembly.wasm"]:
            tar.add(build / "bin" / name, arcname=f"./{name}", filter=clean)
        types = build / "lib" / "types"
        tar.add(types, arcname="types", recursive=False, filter=clean)
        for path in sorted(types.iterdir()):
            tar.add(path, arcname=f"types/{path.name}", filter=clean)
    return gzip.compress(buffer.getvalue(), 9, mtime=0)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--force", action="store_true", help="download even if the files exist")
    parser.add_argument("--pack", type=Path, metavar="BUILD",
                        help="package this VTK.wasm build directory as the bundle")
    args = parser.parse_args()
    bundle = DOCS / BUNDLE["target"]
    label = bundle.relative_to(DOCS)
    if args.pack:
        payload = pack(args.pack)
        bundle.parent.mkdir(parents=True, exist_ok=True)
        bundle.write_bytes(payload)
        if sha256(payload) != BUNDLE["sha256"]:
            raise SystemExit(f"{label}: packed {len(payload)} bytes with sha256 {sha256(payload)}, "
                             "not the pinned checksum. Update BUNDLE and test the viewer.")
    elif not bundle.exists() or sha256(bundle.read_bytes()) != BUNDLE["sha256"] or (args.force and "url" in BUNDLE):
        if "url" not in BUNDLE:
            raise SystemExit(f"{label} is missing or does not match its checksum. It is a local "
                             "build; see the note at the top of this script.")
        bundle.parent.mkdir(parents=True, exist_ok=True)
        bundle.write_bytes(download(BUNDLE["url"], BUNDLE["sha256"]))
    print(f"{label}: VTK.wasm {BUNDLE['version']}")
    loader = DOCS / LOADER["target"]
    if args.force or not all((loader / name).exists() for name in LOADER["members"].values()):
        archive = tarfile.open(fileobj=io.BytesIO(download(LOADER["url"], LOADER["sha256"])), mode="r:gz")
        loader.mkdir(parents=True, exist_ok=True)
        for member, name in LOADER["members"].items():
            (loader / name).write_bytes(archive.extractfile(member).read())
    print(f"{loader.relative_to(DOCS)}: @kitware/vtk-wasm {LOADER['version']}")


if __name__ == "__main__":
    main()
