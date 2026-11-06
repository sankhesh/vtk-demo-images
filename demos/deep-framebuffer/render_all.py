import argparse
import json
import os
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont, PngImagePlugin

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BG = (14, 19, 27)
PANEL_BG = (31, 40, 52)
FONTS = Path(os.environ.get("FONT_DIR", "/System/Library/Fonts/Supplemental"))


def font(name, size):
    return ImageFont.truetype(str(FONTS / name), size)


class Renders:
    def __init__(self, build, dawn, data, captures):
        self.build = build
        self.data = data
        self.captures = captures
        library = dawn / "lib" / "libwebgpu_dawn.dylib"
        self.env = dict(os.environ, VTK_WEBGPU_LIBRARY=str(library), DYLD_LIBRARY_PATH=str(library.parent))
        self.presets = json.loads((HERE / "presets.json").read_text())

    def run(self, command, options, output):
        env = dict(self.env, **options)
        result = subprocess.run([str(c) for c in command], env=env, capture_output=True, text=True)
        output.with_suffix(".log").write_text(result.stdout + result.stderr)
        result.check_returncode()
        if "ERR|" in result.stderr or "Validation Error" in result.stderr:
            raise RuntimeError(f"render error, see {output.with_suffix('.log')}")
        return json.loads(Path(str(output) + ".json").read_text())

    def capture(self, executable, name, scene, data, mode, options):
        output = self.captures / f"{name}-{mode}.png"
        if mode == "deep":
            options = dict(options, BLOG_DEEP_STATISTICS="1")
        print(f"capturing {name} {mode}", flush=True)
        tiles = 15 if mode == "deep" else 5
        meta = self.run([self.build / executable, scene, data, output, mode, 3000, tiles, 2, 0, 0, 64],
                        options, output)
        if Image.open(output).size != (3000, 2400):
            raise RuntimeError(f"unexpected size: {output}")
        if mode == "deep" and meta.get("overflow_tiles", 0) != 0:
            raise RuntimeError(f"deep framebuffer pool overflow: {output}")
        if mode == "peel" and not meta["depth_peeling_used"]:
            raise RuntimeError(f"depth peeling inactive: {output}")
        return output

    def scan(self, scene):
        options = self.presets["scans"][scene]["environment"]
        return self.capture("render-scenes", scene, scene, self.data, "deep", options)

    def impact(self, variant, mode="deep"):
        impact = self.presets["impact"]
        entry = next(v for v in impact["variants"] if v["name"] == variant)
        options = dict(impact["common_environment"], **entry["environment"])
        data = self.data / f"impact_yA31_{entry['cycle']}.vti"
        return self.capture("render-impact", variant, "impact", data, mode, options)

    def depth_order(self, mode, red_front):
        output = self.captures / f"depth-order-{mode}-{'red' if red_front else 'blue'}.png"
        print(f"capturing depth order {mode}, {'red' if red_front else 'blue'} in front", flush=True)
        return output, self.run([self.build / "render-depth-order", mode, int(red_front), output], {}, output)


def content_box(path):
    array = np.asarray(Image.open(path).convert("RGB")).astype(int)
    yy, xx = np.where(np.max(abs(array - np.array(BG)), axis=2) > 8)
    cx, cy = (xx.min() + xx.max() + 1) / 2, (yy.min() + yy.max() + 1) / 2
    width = max((xx.max() - xx.min() + 1) * 1.10, (yy.max() - yy.min() + 1) * 1.10 * 1.25)
    height = width / 1.25
    return (round(cx - width / 2), round(cy - height / 2), round(cx + width / 2), round(cy + height / 2))


def crop(path, box):
    image = Image.open(path).convert("RGB")
    out = Image.new("RGB", (box[2] - box[0], box[3] - box[1]), BG)
    clipped = (max(box[0], 0), max(box[1], 0), min(box[2], image.width), min(box[3], image.height))
    out.paste(image.crop(clipped), (clipped[0] - box[0], clipped[1] - box[1]))
    return out


def method_comparison(target, sources):
    bounds = []
    for path in sources:
        a = np.asarray(Image.open(path).convert("RGB")).astype(int)
        yy, xx = np.where(np.max(abs(a - np.array(BG)), axis=2) > 8)
        bounds.append((int(xx.min()), int(yy.min()), int(xx.max() + 1), int(yy.max() + 1)))
    left, top = min(b[0] for b in bounds), min(b[1] for b in bounds)
    right, bottom = max(b[2] for b in bounds), max(b[3] for b in bounds)
    cx, cy = (left + right) / 2, (top + bottom) / 2
    width = max((right - left) * 1.08, (bottom - top) * 1.08 * 1.25)
    height = width / 1.25
    box = (round(cx - width / 2), round(cy - height / 2), round(cx + width / 2), round(cy + height / 2))
    panel_width, panel_height, header, gap, footer = 1500, 1200, 130, 24, 78
    output = Image.new("RGB", (3 * panel_width + 2 * gap, header + panel_height + footer), BG)
    draw = ImageDraw.Draw(output)
    bold, regular = font("Arial Bold.ttf", 50), font("Arial.ttf", 33)
    labels = [("OpenGL OIT", "Weighted average"),
              ("WebGPU deep framebuffer", "Nearest 16 fragments per pixel"),
              ("OpenGL depth peeling", "Maximum 64 iterations")]
    for i, (path, (title, subtitle)) in enumerate(zip(sources, labels)):
        x = i * (panel_width + gap)
        output.paste(crop(path, box).resize((panel_width, panel_height), Image.Resampling.LANCZOS), (x, header))
        draw.text((x + 35, 22), title, font=bold, fill=(240, 244, 249))
        draw.text((x + 35, 83), subtitle, font=regular, fill=(188, 202, 216))
        if i < 2:
            draw.rectangle((x + panel_width, 0, x + panel_width + gap - 1, header + panel_height + footer),
                           fill=PANEL_BG)
    draw.text((35, header + panel_height + 23),
              "LANL Deep Water Impact  |  yA31  |  12.00047 s  |  Data: Patchett and Gisler, LANL",
              font=regular, fill=(201, 212, 225))
    meta = PngImagePlugin.PngInfo()
    meta.add_text("Title", "VTK transparency comparison - LANL Deep Water Impact")
    meta.add_text("Data credit",
                  "John M. Patchett and Galen R. Gisler, Los Alamos National Laboratory, LA-UR-17-21595")
    output.save(target, pnginfo=meta)


def depth_order_figure(target, renders):
    labels = {"weighted": "OpenGL weighted average OIT", "deep": "WebGPU deep framebuffer",
              "peel": "OpenGL depth peeling"}
    out = Image.new("RGB", (1832, 1032), BG)
    draw = ImageDraw.Draw(out)
    title, small = font("Arial.ttf", 24), font("Arial.ttf", 22)
    for column, (mode, label) in enumerate(labels.items()):
        x = column * 616
        draw.text((x + 20, 20), label, fill="white", font=title)
        for row, red_front in enumerate([True, False]):
            y = 70 + row * 480
            path, record = renders.depth_order(mode, red_front)
            draw.text((x + 20, y), f"{'Red' if red_front else 'Blue'} layer in front", fill="white", font=small)
            out.paste(Image.open(path), (x, y + 35))
            rgb = ", ".join(str(v) for v in record["overlap_rgb"])
            draw.text((x + 20, y + 442), f"Overlap RGB: ({rgb})", fill="white", font=small)
    out.save(target)


def main():
    parser = argparse.ArgumentParser(description="Capture and compose the deep framebuffer renders.")
    parser.add_argument("--vtk", default=os.environ.get("VTK_DIR"), required="VTK_DIR" not in os.environ,
                        help="VTK build with OpenGL and WebGPU (default: $VTK_DIR)")
    parser.add_argument("--dawn", default=os.environ.get("DAWN", "~/Projects/dawn/install-release"),
                        help="Dawn install prefix (default: $DAWN or ~/Projects/dawn/install-release)")
    parser.add_argument("--build", default=ROOT / "build" / "deep-framebuffer")
    parser.add_argument("--out", default=os.environ.get("OUT", ROOT / "docs" / "renders" / "deep-framebuffer"))
    args = parser.parse_args()

    dawn = Path(args.dawn).expanduser()
    build, out = Path(args.build), Path(args.out)
    data = Path(os.environ.get("VTK_DEMO_DATA", "~/Data/SampleData/vtk-demos")).expanduser() / "deep-framebuffer"
    subprocess.run(["cmake", "-S", HERE, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                    f"-DVTK_DIR={Path(args.vtk).expanduser()}", f"-DDawn_DIR={dawn}/lib/cmake/Dawn"], check=True)
    subprocess.run(["cmake", "--build", build], check=True)
    captures = build / "captures"
    captures.mkdir(parents=True, exist_ok=True)
    out.mkdir(parents=True, exist_ok=True)
    renders = Renders(build, dawn, data, captures)

    for scene in ["boston_teapot", "bonsai", "engine"]:
        source = renders.scan(scene)
        crop(source, content_box(source)).save(out / f"{scene}-deep-full.png")
    method_comparison(out / "impact-12-oit-comparison.png",
                      [renders.impact("impact-12", mode) for mode in ["weighted", "deep", "peel"]])
    depth_order_figure(out / "depth-order-comparison.png", renders)
    print(f"wrote the deep framebuffer renders to {out}")


if __name__ == "__main__":
    main()
