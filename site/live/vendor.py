"""Download the pinned VTK.wasm runtime into docs/vendor and verify its checksums.

The VTK.wasm nightly is published at a moving URL that is overwritten every day, so the
checksum only matches the bundle that was vendored. When it no longer matches, pick a new
nightly deliberately: update the version and checksum here, re-run, and test the viewer.
"""
import argparse
import hashlib
import io
import tarfile
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
DOCS = HERE.parents[1] / "docs"

BUNDLE = {
    "version": "9.7.20261206",
    "url": "https://raw.githubusercontent.com/Kitware/vtk-wasm/dist/latest/vtk-wasm32-emscripten.tar.gz",
    "sha256": "e96c5977557ff254d430070a448285762d57581a04faa66ffb237a8551a91349",
    "target": "vendor/vtk-wasm/9.7.20261206/vtk-wasm32-emscripten.tar.gz",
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


def download(url, sha256):
    with urllib.request.urlopen(url) as response:
        payload = response.read()
    digest = hashlib.sha256(payload).hexdigest()
    if digest != sha256:
        raise SystemExit(f"{url}\n  expected {sha256}\n  received {digest}\n"
                         "The upstream file changed; see the note at the top of this script.")
    return payload


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--force", action="store_true", help="download even if the files exist")
    args = parser.parse_args()
    bundle = DOCS / BUNDLE["target"]
    if args.force or not bundle.exists() or hashlib.sha256(bundle.read_bytes()).hexdigest() != BUNDLE["sha256"]:
        bundle.parent.mkdir(parents=True, exist_ok=True)
        bundle.write_bytes(download(BUNDLE["url"], BUNDLE["sha256"]))
    print(f"{bundle.relative_to(DOCS)}: VTK.wasm {BUNDLE['version']}")
    loader = DOCS / LOADER["target"]
    if args.force or not all((loader / name).exists() for name in LOADER["members"].values()):
        archive = tarfile.open(fileobj=io.BytesIO(download(LOADER["url"], LOADER["sha256"])), mode="r:gz")
        loader.mkdir(parents=True, exist_ok=True)
        for member, name in LOADER["members"].items():
            (loader / name).write_bytes(archive.extractfile(member).read())
    print(f"{loader.relative_to(DOCS)}: @kitware/vtk-wasm {LOADER['version']}")


if __name__ == "__main__":
    main()
