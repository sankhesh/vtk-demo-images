"""Verify external inputs and prepare the original scalar and anatomy grids."""
import argparse
import importlib.util
import json
import os
from pathlib import Path

import nibabel as nib
import numpy as np

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, default=os.environ.get("VTK_DEMO_DATA"))
    parser.add_argument("--work", type=Path, default=os.environ.get("VTK_PBR_WORK"))
    args = parser.parse_args()
    if args.data is None or args.work is None:
        parser.error("set --data and --work, or use render_all.py")
    data, work = args.data.expanduser().resolve(), args.work.expanduser().resolve()
    evidence = work / "evidence"
    evidence.mkdir(parents=True, exist_ok=True)
    (work / "verification").mkdir(exist_ok=True)
    prepared = data / "pbr-vtk10/prepared"
    prepared.mkdir(parents=True, exist_ok=True)

    spec = importlib.util.spec_from_file_location("demo_fetch", REPO / "data/fetch.py")
    fetch = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(fetch)
    manifest = json.loads((REPO / "data/datasets.json").read_text())
    datasets = [d for d in manifest["datasets"] if d["demo"] == "pbr-vtk10"]
    entries = {f["path"]: f for d in datasets for f in d["files"]}
    for path, entry in entries.items():
        if not fetch.verify(data / path, entry):
            raise RuntimeError(f"Missing or modified input: {data / path}. "
                               "Run python3 data/fetch.py --demo pbr-vtk10 first.")

    def input_record(path):
        entry = dict(entries[path])
        entry["file"] = str(data / path)
        return entry

    def dataset_record(key, paths):
        dataset = next(d for d in datasets if d["id"] == key)
        return {**{k: v for k, v in dataset.items() if k not in ("files", "url_templates")},
                "inputs": [input_record(p) for p in paths]}

    # Preserve the provider's 512^3, little-endian float32 values in ZYX order.
    raw = data / "pbr-vtk10/magnetic-reconnection.raw"
    simulation = prepared / "magnetic-reconnection.npy"
    scalar = np.memmap(raw, dtype="<f4", mode="r", shape=(512, 512, 512))
    np.save(simulation, scalar)
    runtime = {
        "studio": dataset_record("pbr-vtk10-studios", ["pbr-vtk10/studio-small-09-2k.hdr"]),
        "outdoor": dataset_record("pbr-vtk10-vtk-data", ["vtk-testing/Data/spiaggia_di_mondello_1k.hdr"]),
        "tooth": dataset_record("pbr-vtk10-vtk-data", ["vtk-testing/Data/tooth.nhdr", "vtk-testing/Data/tooth.raw"]),
        "helmet": dataset_record("pbr-vtk10-flight-helmet", [p for p in entries if "/flight-helmet/" in p]),
        "simulation": dataset_record("pbr-vtk10-reconnection", ["pbr-vtk10/magnetic-reconnection.raw"]),
    }
    runtime["simulation"]["inputs"].insert(0, {"file": str(simulation), "sha256": fetch.digest(simulation, "sha256")})

    anatomy = json.loads((HERE / "presets/anatomy.json").read_text())
    groups = anatomy.pop("groups")
    folder = data / "pbr-vtk10/totalseg-s0011"
    reference = nib.as_closest_canonical(nib.load(folder / "ct.nii.gz"))
    if (list(reference.shape) != anatomy["dimensions_xyz"] or
            not np.allclose(reference.header.get_zooms()[:3], anatomy["spacing_xyz"]) or
            not np.allclose(reference.affine[:3, 3], anatomy["origin_xyz"])):
        raise RuntimeError("The CT grid does not match the anatomy preset")
    anatomy["inputs"] = [input_record(p) for p in entries if "/totalseg-s0011/" in p]
    anatomy["arrays"] = {}
    for group, names in groups.items():
        combined = np.zeros(reference.shape, dtype=np.uint8)
        for name in names:
            image = nib.as_closest_canonical(nib.load(folder / "segmentations" / (name + ".nii.gz")))
            if image.shape != reference.shape or not np.allclose(image.affine, reference.affine):
                raise RuntimeError(f"Mask grid differs from the CT: {name}")
            combined[np.asanyarray(image.dataobj) > 0] = 1
        if not combined.any():
            raise RuntimeError(f"Empty anatomy group: {group}")
        target = prepared / (group + ".npy")
        np.save(target, np.ascontiguousarray(combined.transpose(2, 1, 0)))
        anatomy["arrays"][group] = {"file": str(target), "members": names,
                                    "sha256": fetch.digest(target, "sha256"),
                                    "nonzero_voxels": int(combined.sum())}
        print(f"Prepared {group}: {combined.sum()} voxels", flush=True)
    write_json(evidence / "human-body.json", anatomy)
    runtime["human_body"] = dataset_record("pbr-vtk10-torso", [p for p in entries if "/totalseg-s0011/" in p])
    write_json(evidence / "datasets.json", runtime)

    for name in ("tissue-materials", "tissue-studio", "skin-envelope"):
        preset = json.loads((HERE / "presets" / (name + ".json")).read_text())
        if name == "tissue-studio":
            for entry in preset["inputs"]:
                entry["file"] = str(data / entry["path"])
        if name == "skin-envelope":
            preset["source_ct"]["file"] = str(data / preset["source_ct"]["path"])
        write_json(evidence / (name + ".json"), preset)
    print(f"Verified {len(entries)} inputs; prepared runtime manifests in {evidence}")


if __name__ == "__main__":
    main()
