import argparse
import hashlib
import io
import json
import os
import sys
import urllib.request
import zipfile

MANIFEST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "datasets.json")
ALGORITHMS = ("sha512", "sha256", "md5")


class RangeReader(io.RawIOBase):
    def __init__(self, url):
        self.url = url
        self.pos = 0
        head = urllib.request.urlopen(urllib.request.Request(url, method="HEAD"))
        self.size = int(head.headers["Content-Length"])

    def seekable(self):
        return True

    def readable(self):
        return True

    def tell(self):
        return self.pos

    def seek(self, offset, whence=0):
        base = {0: 0, 1: self.pos, 2: self.size}[whence]
        self.pos = base + offset
        return self.pos

    def readinto(self, buffer):
        if self.pos >= self.size or len(buffer) == 0:
            return 0
        end = min(self.size, self.pos + len(buffer)) - 1
        request = urllib.request.Request(self.url, headers={"Range": f"bytes={self.pos}-{end}"})
        data = urllib.request.urlopen(request).read()
        buffer[: len(data)] = data
        self.pos += len(data)
        return len(data)


def digest(path, algorithm):
    h = hashlib.new(algorithm)
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 24), b""):
            h.update(chunk)
    return h.hexdigest()


def verify(path, entry):
    if not os.path.exists(path) or os.path.getsize(path) != entry["size"]:
        return False
    algorithm = next(a for a in ALGORITHMS if a in entry)
    return digest(path, algorithm) == entry[algorithm]


def copy_stream(source, target):
    os.makedirs(os.path.dirname(target), exist_ok=True)
    partial = target + ".part"
    with open(partial, "wb") as sink:
        while True:
            chunk = source.read(8 << 20)
            if not chunk:
                break
            sink.write(chunk)
    os.replace(partial, target)


def download(entry, dataset, target):
    if "member" in entry:
        archive = zipfile.ZipFile(io.BufferedReader(RangeReader(entry["url"]), buffer_size=8 << 20))
        with archive.open(entry["member"]) as source:
            copy_stream(source, target)
        return
    urls = [entry["url"]] if "url" in entry else [
        t.format(**entry) for t in dataset.get("url_templates", [])]
    last = None
    for url in urls:
        try:
            with urllib.request.urlopen(url) as source:
                copy_stream(source, target)
            return
        except OSError as error:
            last = error
    raise RuntimeError(f"could not download {entry['path']}: {last}")


def main():
    parser = argparse.ArgumentParser(description="Fetch and verify the demo datasets.")
    parser.add_argument("--root", help="data root (default: $VTK_DEMO_DATA or the manifest default)")
    parser.add_argument("--demo", action="append", help="only datasets for this demo (repeatable)")
    parser.add_argument("--verify", action="store_true", help="check files without downloading")
    args = parser.parse_args()

    manifest = json.load(open(MANIFEST))
    root = os.path.expanduser(
        args.root or os.environ.get(manifest["root_variable"]) or manifest["default_root"])
    failures = 0
    for dataset in manifest["datasets"]:
        if args.demo and dataset["demo"] not in args.demo:
            continue
        print(f"{dataset['id']}: {dataset['title']}")
        for entry in dataset["files"]:
            target = os.path.join(root, entry["path"])
            if verify(target, entry):
                status = "ok"
            elif args.verify:
                status = "missing or modified"
                failures += 1
            else:
                download(entry, dataset, target)
                status = "downloaded" if verify(target, entry) else "checksum mismatch"
                failures += status != "downloaded"
            if status != "ok":
                print(f"  {status}: {entry['path']}")
            if entry.get("extract") and status in ("ok", "downloaded"):
                destination = os.path.dirname(target)
                with zipfile.ZipFile(target) as archive:
                    missing = [m for m in archive.namelist()
                               if not os.path.exists(os.path.join(destination, m))]
                    if missing:
                        archive.extractall(destination, missing)
                        print(f"  extracted {len(missing)} files from {os.path.basename(target)}")
    print(f"data root: {root}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
