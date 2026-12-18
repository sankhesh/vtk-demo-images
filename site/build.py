import html
import json
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DOCS = os.path.join(ROOT, "docs")
LIVE = os.path.join(HERE, "live")
THUMB_WIDTH = 1200
POSTER_WIDTH = 1600
RAIL_WIDTH = 360
LIVE_FILES = ["app.js", "assets.js", "runtime.js", "viewer.js", "volumes.js", "scenes.json"]


def png_size(path):
    with open(path, "rb") as f:
        header = f.read(24)
    return struct.unpack(">II", header[16:24])


def jpeg(source, target, width, quality=85):
    if os.path.exists(target) and os.path.getmtime(target) >= os.path.getmtime(source):
        return
    os.makedirs(os.path.dirname(target), exist_ok=True)
    subprocess.run(["sips", "-Z", str(width), "-s", "format", "jpeg", "-s", "formatOptions",
                    str(quality), source, "--out", target], check=True, stdout=subprocess.DEVNULL)


def tree_link(gallery, path):
    return f"{gallery['repository']}/tree/{gallery['branch']}/{path}"


def esc(text):
    return html.escape(text, quote=True)


def scaled(width, height, limit):
    if width <= limit:
        return width, height
    return limit, round(height * limit / width)


def render_section(gallery, section, datasets, index, live_scenes):
    demo = section["demo"]
    out = [f'<section class="gallery-section" id="{esc(section["id"])}">', '<header class="section-head">',
           f'<p class="section-index">{index:02d}</p>', f'<h2>{esc(section["title"])}</h2>',
           f'<p class="summary">{esc(section["summary"])}</p>']
    linked = [s for s in live_scenes if s.get("gallery") == demo]
    if linked:
        out.append('<p class="live-links"><span>Open live:</span> ' + " ".join(
            f'<a href="#live/{esc(s["id"])}">{esc(s["title"])}</a>' for s in linked) + "</p>")
    out += ['<details class="provenance"><summary>Program, VTK revision and data</summary><dl class="meta">',
            f'<dt>Source</dt><dd><a href="{esc(tree_link(gallery, section["program"]))}">'
            f'{esc(section["program"])}</a></dd>',
            f'<dt>VTK</dt><dd>{esc(section["vtk"])}</dd>', '<dt>Data</dt><dd><ul>']
    for key in section["datasets"]:
        d = datasets[key]
        out.append(f'<li><a href="{esc(d["landing"])}">{esc(d["title"])}</a>. '
                   f'{esc(d["credit"])}. <span class="license">{esc(d["license"])}</span></li>')
    for credit in section.get("credits", []):
        out.append(f"<li>{esc(credit)}</li>")
    out.append("</ul></dd>")
    if section.get("originals"):
        path = section["originals"]
        if not os.path.isdir(os.path.join(ROOT, path)):
            sys.exit(f"missing native captures: {path}")
        out.append(f'<dt>Originals</dt><dd><a href="{esc(tree_link(gallery, path))}">'
                   'Native full-resolution PNG captures</a></dd>')
    out += ["</dl></details>", "</header>", '<div class="gallery">']
    for image in section["images"]:
        rel = f"renders/{demo}/{image['file']}"
        full = os.path.join(DOCS, rel)
        if not os.path.exists(full):
            sys.exit(f"missing render: {full}")
        thumb_rel = f"renders/{demo}/thumbs/{os.path.splitext(image['file'])[0]}.jpg"
        jpeg(full, os.path.join(DOCS, thumb_rel), THUMB_WIDTH)
        width, height = png_size(full)
        tw, th = scaled(width, height, THUMB_WIDTH)
        megabytes = os.path.getsize(full) / 1e6
        source = image.get("source")
        source_link = ""
        if source:
            path = f"demos/{demo}/{source}"
            source_link = f' · <a href="{esc(tree_link(gallery, path))}">{esc(source)}</a>'
        out.append(
            f'<figure><a href="{esc(rel)}"><img src="{esc(thumb_rel)}" width="{tw}" height="{th}" '
            f'loading="lazy" decoding="async" alt="{esc(image["caption"])}"></a>'
            f'<figcaption><strong>{esc(image["title"])}</strong> {esc(image["caption"])}'
            f'<span class="size">{width} × {height} PNG, {megabytes:.1f} MB{source_link}</span>'
            f"</figcaption></figure>")
    out += ["</div>", "</section>"]
    return "\n".join(out)


def build_live(scenes):
    target = os.path.join(DOCS, "live")
    os.makedirs(target, exist_ok=True)
    for name in LIVE_FILES:
        shutil.copyfile(os.path.join(LIVE, name), os.path.join(target, name))
    for scene in scenes["scenes"]:
        # Scenes with a native capture use it; the volume scenes have only a capture of the live
        # viewer, kept with its sources under site/live/posters.
        poster = scene["poster"]
        source = os.path.join(ROOT, poster) if poster.startswith("site/") else os.path.join(DOCS, poster)
        if not os.path.exists(source):
            sys.exit(f"missing poster: {source}")
        jpeg(source, os.path.join(target, "posters", f"{scene['id']}.jpg"), POSTER_WIDTH, 82)
        jpeg(source, os.path.join(target, "posters", f"{scene['id']}-thumb.jpg"), RAIL_WIDTH, 80)
    for path in [scenes["runtime"]["bundle"], scenes["runtime"]["loader"], "live/data/manifest.json"]:
        if not os.path.exists(os.path.join(DOCS, path)):
            sys.exit(f"missing {path}: run site/live/vendor.py and site/live/prepare.py")


ICONS = {
    "orbit": '<path d="M12 5c4.4 0 8 1.8 8 4s-3.6 4-8 4-8-1.8-8-4" /><path d="M7.5 15.6C5.4 14.9 4 13.6 4 12" />'
             '<path d="M16 17l-3 2 3 2" /><path d="M20 12c0 2.6-4.1 4.7-9 5" />',
    "backdrop": '<rect x="3.5" y="5" width="17" height="14" rx="2.5" /><path d="M3.5 15l5-4 4 3 3-2 5 4" />',
    "reset": '<path d="M4 12a8 8 0 1 0 2.4-5.7" /><path d="M4 4v4h4" />',
    "fullscreen": '<path d="M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5" />',
}


def icon(name):
    return (f'<svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.7" '
            f'stroke-linecap="round" stroke-linejoin="round">{ICONS[name]}</svg>')


def main():
    gallery = json.load(open(os.path.join(HERE, "gallery.json")))
    manifest = json.load(open(os.path.join(ROOT, "data", "datasets.json")))
    scenes = json.load(open(os.path.join(LIVE, "scenes.json")))
    datasets = {d["id"]: d for d in manifest["datasets"]}
    live = gallery["live"]
    build_live(scenes)
    nav = " ".join(f'<a href="#{esc(s["id"])}">{esc(s["title"])}</a>' for s in gallery["sections"])
    intro = "\n".join(f"<p>{esc(p)}</p>" for p in gallery["intro"])
    sections = "\n".join(render_section(gallery, s, datasets, i + 1, scenes["scenes"])
                         for i, s in enumerate(gallery["sections"]))
    count = sum(len(s["images"]) for s in gallery["sections"])
    runtime = scenes["runtime"]
    first = scenes["scenes"][0]
    page = f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>{esc(gallery["title"])}</title>
<meta name="description" content="{esc(live["lede"])}">
<meta name="theme-color" content="#07090d">
<link rel="stylesheet" href="style.css">
<link rel="preload" href="live/posters/{esc(first["id"])}.jpg" as="image">
<link rel="modulepreload" href="live/app.js">
</head>
<body>
<header class="topbar">
<a class="brand" href="#live"><span class="brand-mark" aria-hidden="true"></span>VTK <span>WebGPU</span></a>
<nav aria-label="Page"><a href="#live">Live</a><a href="#gallery">Gallery</a><a href="#data">Data</a><a href="{esc(gallery["repository"])}">GitHub</a></nav>
</header>
<section class="hero" id="live" data-view="poster" aria-label="Live WebGPU viewer">
<div class="stage-shell">
<img class="poster" id="poster" alt="" fetchpriority="high" src="live/posters/{esc(first["id"])}.jpg">
<div class="stage" id="stage"><canvas id="vtk-canvas" aria-label="Interactive 3D view. Drag to rotate, shift-drag to pan."></canvas></div>
<div class="split" id="split" hidden>
<div class="split-line"><button class="split-handle" id="split-handle" type="button" aria-label="Move the comparison divider"><span></span></button></div>
<span class="split-tag left">Blending in draw order</span><span class="split-tag right">Deep framebuffer</span>
</div>
<div class="shade" aria-hidden="true"></div>
<div class="status" id="status" data-kind="idle"><span class="status-dot" aria-hidden="true"></span><span id="status-text">Live viewer</span></div>
<div class="loader" id="loader" hidden>
<svg class="loader-ring" viewBox="0 0 60 60" aria-hidden="true"><circle cx="30" cy="30" r="26" /><circle id="loader-ring" cx="30" cy="30" r="26" /></svg>
<div><p class="loader-label" id="loader-label"></p><p class="loader-detail" id="loader-detail"></p>
<button class="loader-action" id="loader-action" type="button" hidden></button></div>
</div>
<div class="toast" id="toast" role="status"></div>
</div>
<div class="hero-copy">
<p class="eyebrow">{esc(live["eyebrow"])}</p>
<h1>{esc(live["headline"])}</h1>
<p class="lede">{esc(live["lede"])}</p>
</div>
<div class="scene-copy" aria-live="polite">
<p class="kicker" id="scene-kicker"></p>
<h2 id="scene-title"></h2>
<p class="scene-summary" id="scene-summary"></p>
<p class="scene-meta" id="scene-meta"></p>
<p class="scene-credit" id="scene-credit"></p>
</div>
<aside class="panel" aria-label="Scene controls">
<div class="controls" id="controls"></div>
<div class="tools">
<button class="tool" id="tool-orbit" type="button" aria-pressed="true" title="Auto-rotate">{icon("orbit")}<span>Rotate</span></button>
<button class="tool" id="tool-backdrop" type="button" aria-pressed="false" title="Show the environment">{icon("backdrop")}<span>Backdrop</span></button>
<button class="tool" id="tool-reset" type="button" title="Reset the camera">{icon("reset")}<span>Reset</span></button>
<button class="tool" id="tool-fullscreen" type="button" title="Full screen">{icon("fullscreen")}<span>Full screen</span></button>
</div>
<p class="hint">Drag to rotate, shift-drag to pan. Click the view, then scroll to zoom.</p>
</aside>
<nav class="rail" id="rail" aria-label="Live scenes"></nav>
</section>
<main id="gallery">
<section class="gallery-intro">
<p class="eyebrow">Published renders</p>
<h2>{esc(gallery["title"])}</h2>
{intro}
<nav class="section-nav" aria-label="Gallery sections">{nav}</nav>
</section>
{sections}
</main>
<footer id="data">
<p>{count} published images. Select an image for a larger view; each links to its full-resolution PNG.</p>
<p>The live viewer runs VTK.wasm {esc(runtime["vtk"])} through {esc(runtime["package"])}. Its meshes, textures and environments are generated by
<a href="{esc(tree_link(gallery, "site/live/prepare.py"))}">site/live/prepare.py</a> from the datasets credited above and in each scene's caption;
<a href="{esc(gallery["repository"])}">source code and the data manifest are on GitHub</a>.</p>
</footer>
<dialog class="lightbox" id="lightbox" aria-label="Image viewer">
<button class="lightbox-close" type="button" aria-label="Close">×</button>
<button class="lightbox-prev" type="button" aria-label="Previous image">‹</button>
<figure><img alt=""><figcaption><span class="lightbox-caption"></span><a class="lightbox-full" href="#">Full-resolution PNG</a></figcaption></figure>
<button class="lightbox-next" type="button" aria-label="Next image">›</button>
</dialog>
<script type="module" src="live/app.js"></script>
</body>
</html>
"""
    os.makedirs(DOCS, exist_ok=True)
    with open(os.path.join(DOCS, "index.html"), "w") as f:
        f.write(page)
    shutil.copyfile(os.path.join(HERE, "style.css"), os.path.join(DOCS, "style.css"))
    open(os.path.join(DOCS, ".nojekyll"), "w").close()
    print(f"wrote {os.path.join(DOCS, 'index.html')} with {count} images and {len(scenes['scenes'])} live scenes")


if __name__ == "__main__":
    main()
