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
THUMB_WIDTH = 1200


def png_size(path):
    with open(path, "rb") as f:
        header = f.read(24)
    return struct.unpack(">II", header[16:24])


def thumbnail(source, target):
    if os.path.exists(target) and os.path.getmtime(target) >= os.path.getmtime(source):
        return
    os.makedirs(os.path.dirname(target), exist_ok=True)
    subprocess.run(["sips", "-Z", str(THUMB_WIDTH), "-s", "format", "jpeg", "-s", "formatOptions",
                    "85", source, "--out", target], check=True, stdout=subprocess.DEVNULL)


def tree_link(gallery, path):
    return f"{gallery['repository']}/tree/{gallery['branch']}/{path}"


def esc(text):
    return html.escape(text, quote=True)


def render_section(gallery, section, datasets):
    demo = section["demo"]
    out = [f'<section id="{esc(section["id"])}">', f'<h2>{esc(section["title"])}</h2>',
           f'<p class="summary">{esc(section["summary"])}</p>', '<dl class="meta">',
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
    out += ["</dl>", '<div class="grid">']
    for image in section["images"]:
        rel = f"renders/{demo}/{image['file']}"
        full = os.path.join(DOCS, rel)
        if not os.path.exists(full):
            sys.exit(f"missing render: {full}")
        thumb_rel = f"renders/{demo}/thumbs/{os.path.splitext(image['file'])[0]}.jpg"
        thumbnail(full, os.path.join(DOCS, thumb_rel))
        width, height = png_size(full)
        megabytes = os.path.getsize(full) / 1e6
        source = image.get("source")
        source_link = ""
        if source:
            path = f"demos/{demo}/{source}"
            source_link = f' · <a href="{esc(tree_link(gallery, path))}">{esc(source)}</a>'
        out.append(
            f'<figure><a href="{esc(rel)}"><img src="{esc(thumb_rel)}" loading="lazy" '
            f'alt="{esc(image["caption"])}"></a>'
            f'<figcaption><strong>{esc(image["title"])}</strong> {esc(image["caption"])}'
            f'<span class="size">{width} × {height} PNG, {megabytes:.1f} MB{source_link}</span>'
            f"</figcaption></figure>")
    out += ["</div>", "</section>"]
    return "\n".join(out)


def main():
    gallery = json.load(open(os.path.join(HERE, "gallery.json")))
    manifest = json.load(open(os.path.join(ROOT, "data", "datasets.json")))
    datasets = {d["id"]: d for d in manifest["datasets"]}
    nav = " ".join(f'<a href="#{esc(s["id"])}">{esc(s["title"])}</a>' for s in gallery["sections"])
    intro = "\n".join(f"<p>{esc(p)}</p>" for p in gallery["intro"])
    sections = "\n".join(render_section(gallery, s, datasets) for s in gallery["sections"])
    count = sum(len(s["images"]) for s in gallery["sections"])
    page = f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{esc(gallery["title"])}</title>
<link rel="stylesheet" href="style.css">
</head>
<body>
<header>
<h1>{esc(gallery["title"])}</h1>
{intro}
<nav>{nav}</nav>
</header>
<main>
{sections}
</main>
<footer>
<p>{count} images. Select an image to open the full-resolution PNG.
<a href="{esc(gallery["repository"])}">Source code and data manifest on GitHub</a>.</p>
</footer>
</body>
</html>
"""
    os.makedirs(DOCS, exist_ok=True)
    with open(os.path.join(DOCS, "index.html"), "w") as f:
        f.write(page)
    shutil.copyfile(os.path.join(HERE, "style.css"), os.path.join(DOCS, "style.css"))
    open(os.path.join(DOCS, ".nojekyll"), "w").close()
    print(f"wrote {os.path.join(DOCS, 'index.html')} with {count} images")


if __name__ == "__main__":
    main()
