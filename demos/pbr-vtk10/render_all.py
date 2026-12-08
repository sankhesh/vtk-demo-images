"""Render the PBR article figures with a Python-enabled VTK build."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
SCENES = ("simulation", "tooth", "helmet", "human-body", "tissue-torso", "skin-torso")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vtk", type=Path, default=os.environ.get("VTK_DIR"), help="VTK build directory")
    parser.add_argument("--data", type=Path, default=os.environ.get("VTK_DEMO_DATA", "~/Data/SampleData/vtk-demos"))
    parser.add_argument("--work", type=Path, default=REPO / "build/pbr-vtk10", help="ignored staging and metadata directory")
    parser.add_argument("--out", type=Path, default=os.environ.get("OUT"))
    parser.add_argument("--scenes", nargs="+", choices=SCENES, default=list(SCENES))
    parser.add_argument("--backend", choices=("both", "webgpu", "opengl"), default="both",
                        help="OpenGL is used only for the matched helmet comparison")
    parser.add_argument("--quick", action="store_true", help="preview resolution; defaults to build/pbr-vtk10/preview")
    parser.add_argument("--source-commit", default=os.environ.get("VTK_SOURCE_COMMIT"), help="source revision of the supplied build, if known")
    args = parser.parse_args()
    if args.backend == "opengl" and "helmet" not in args.scenes:
        parser.error("the OpenGL comparison requires --scenes helmet")
    if args.vtk is None:
        parser.error("set --vtk or VTK_DIR to a Python-enabled VTK build")
    vtk = args.vtk.expanduser().resolve()
    executable = vtk / "bin" / ("vtkpython.exe" if os.name == "nt" else "vtkpython")
    if not executable.is_file():
        parser.error(f"cannot find {executable}")
    work = args.work.expanduser().resolve()
    out = (args.out or (work / "preview" if args.quick else REPO / "docs/renders/pbr-vtk10")).expanduser().resolve()
    if args.quick and (out == REPO / "docs/renders/pbr-vtk10" or work == REPO / "docs/renders/pbr-vtk10"):
        parser.error("quick previews must use a separate output directory")
    work.mkdir(parents=True, exist_ok=True)
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, VTK_DIR=str(vtk), VTK_DEMO_DATA=str(args.data.expanduser().resolve()),
               VTK_PBR_WORK=str(work), OUT=str(out))
    if args.source_commit:
        env["VTK_SOURCE_COMMIT"] = args.source_commit
    if "VTK_WEBGPU_LIBRARY" not in env:
        dawn = Path(env.get("DAWN_LIB", "~/Projects/dawn/install/lib")).expanduser()
        library = "webgpu_dawn.dll" if os.name == "nt" else ("libwebgpu_dawn.dylib" if os.uname().sysname == "Darwin" else "libwebgpu_dawn.so")
        env["VTK_WEBGPU_LIBRARY"] = str(dawn / library)
    if not Path(env["VTK_WEBGPU_LIBRARY"]).is_file():
        parser.error("set VTK_WEBGPU_LIBRARY or DAWN_LIB to the Dawn runtime used by this build")

    def run(script, arguments=(), backend="webgpu"):
        child = dict(env, VTK_FACTORY_PREFER="RenderingBackend=" + ("WebGPU" if backend == "webgpu" else "OpenGL"))
        subprocess.run([str(executable), str(HERE / script), *map(str, arguments)], env=child, check=True)

    run("prepare.py")
    run("check_ambient_visibility.py")
    # Separate quick and full-resolution staging so a later run cannot mix them.
    native = work / "figures/native"
    if args.quick:
        native = work / "quick/figures/native"
        env["VTK_PBR_WORK"] = str(work / "quick")
        shutil.copytree(work / "evidence", work / "quick/evidence", dirs_exist_ok=True)
        (work / "quick/verification").mkdir(parents=True, exist_ok=True)
    for scene in args.scenes:
        if args.backend != "opengl":
            target = native / (scene + "-webgpu")
            arguments = ["--output", target] + (["--quick"] if args.quick else [])
            if scene in ("simulation", "tooth", "helmet"):
                run("render_pbr.py", ["--scene", scene, *arguments])
            elif scene == "human-body":
                run("render_human_body.py", arguments)
            else:
                run("render_tissue_torso.py", arguments + (["--skin"] if scene == "skin-torso" else []))
        if scene == "helmet" and args.backend != "webgpu":
            if not (native / "helmet-webgpu/captures.json").exists():
                parser.error("render the WebGPU helmet first; its camera is needed for the OpenGL comparison")
            run("render_pbr.py", ["--scene", "helmet", "--backend", "opengl", "--output", native / "helmet-opengl",
                                    *(["--quick"] if args.quick else [])], backend="opengl")
    for capture in native.glob("*/*.png"):
        target = out / "native" / capture.relative_to(native)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(capture, target)
    expected = json.loads((HERE / "captures.json").read_text())["native"]
    if all((native / name).is_file() for name in expected):
        run("compose.py")
    else:
        print("Saved selected native captures. Run all scenes with --backend both to assemble every figure.")
    print(f"Images: {out}\nRuntime metadata: {env['VTK_PBR_WORK']}")


if __name__ == "__main__":
    main()
