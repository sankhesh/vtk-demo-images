"""Prepare web-sized meshes, textures and environments for the live WebGPU viewer.

Run with a Python-enabled VTK build that has NumPy available:

    vtkpython site/live/prepare.py [--data DIR] [--out docs/live/data] [--scenes ...]

Meshes are written as zlib-compressed VTK XML PolyData. Environments are written as
gzip-compressed RGBE pixels in VTK image order, so the browser rebuilds the same
vtkImageData the native renders use.
"""
import argparse
import gzip
import hashlib
import json
import math
import os
import time
from pathlib import Path

import numpy as np
from vtkmodules.util.numpy_support import numpy_to_vtk, vtk_to_numpy
from vtkmodules.vtkCommonCore import vtkPoints, vtkVersion
from vtkmodules.vtkCommonDataModel import vtkCellArray, vtkImageData, vtkPlane, vtkPolyData
from vtkmodules.vtkFiltersCore import (
    vtkCleanPolyData,
    vtkClipPolyData,
    vtkFlyingEdges3D,
    vtkPolyDataConnectivityFilter,
    vtkPolyDataNormals,
    vtkPolyDataTangents,
    vtkQuadricDecimation,
    vtkTriangleFilter,
    vtkWindowedSincPolyDataFilter,
)
from vtkmodules.vtkFiltersCore import vtkProbeFilter
from vtkmodules.vtkImagingCore import vtkImageCast, vtkImageInterpolator, vtkImageResize
from vtkmodules.vtkImagingGeneral import vtkImageGaussianSmooth
from vtkmodules.vtkIOImage import vtkHDRReader, vtkJPEGWriter, vtkNIFTIImageReader, vtkNrrdReader, vtkPNGReader
from vtkmodules.vtkIOXML import vtkXMLPolyDataWriter

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
SCENES = ("environments", "helmet", "reconnection", "tooth", "teapot", "bonsai", "engine", "torso")


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def image(array, spacing=(1, 1, 1), origin=(0, 0, 0)):
    array = np.ascontiguousarray(array)
    out = vtkImageData()
    out.SetDimensions(*array.shape[2::-1])
    out.SetSpacing(*spacing)
    out.SetOrigin(*origin)
    out.GetPointData().SetScalars(numpy_to_vtk(array.ravel(), deep=True))
    return out


def copy(algorithm):
    algorithm.Update()
    out = vtkPolyData()
    out.DeepCopy(algorithm.GetOutput())
    return out


def smooth(mesh, iterations, passband):
    if not iterations:
        return mesh
    f = vtkWindowedSincPolyDataFilter()
    f.SetInputData(mesh)
    f.SetNumberOfIterations(iterations)
    f.SetPassBand(passband)
    f.NormalizeCoordinatesOn()
    f.BoundarySmoothingOff()
    f.FeatureEdgeSmoothingOff()
    return copy(f)


def normals(mesh):
    f = vtkPolyDataNormals()
    f.SetInputData(mesh)
    f.ConsistencyOn()
    f.SplittingOff()
    f.ComputeCellNormalsOff()
    return copy(f)


def contour(volume, value, iterations=0, passband=0.08):
    f = vtkFlyingEdges3D()
    if isinstance(volume, vtkImageData):
        f.SetInputData(volume)
    else:
        f.SetInputConnection(volume)
    f.SetValue(0, value)
    f.ComputeNormalsOff()
    f.ComputeGradientsOff()
    f.ComputeScalarsOff()
    return smooth(copy(f), iterations, passband)


def decimate(mesh, triangles):
    t = vtkTriangleFilter()
    t.SetInputData(mesh)
    mesh = copy(t)
    count = mesh.GetNumberOfPolys()
    if count > triangles:
        d = vtkQuadricDecimation()
        d.SetInputData(mesh)
        d.SetTargetReduction(1 - triangles / count)
        d.VolumePreservationOn()
        mesh = copy(d)
    return normals(mesh)


def strip(mesh, keep=("Normals",)):
    out = vtkPolyData()
    out.SetPoints(mesh.GetPoints())
    out.SetPolys(mesh.GetPolys())
    data = mesh.GetPointData()
    for name in keep:
        array = data.GetArray(name)
        if array is None:
            continue
        if name == "Normals":
            out.GetPointData().SetNormals(array)
        elif name == "TCoords":
            out.GetPointData().SetTCoords(array)
        elif name == "Tangents":
            out.GetPointData().SetTangents(array)
        else:
            out.GetPointData().AddArray(array)
    if data.GetScalars() is not None and data.GetScalars().GetName() in keep:
        out.GetPointData().SetScalars(data.GetScalars())
    return out


class Output:
    def __init__(self, root):
        self.root = root
        self.meshes = {}
        self.textures = {}
        self.environments = {}

    def mesh(self, key, mesh, keep=("Normals",)):
        path = self.root / f"{key}.vtp"
        path.parent.mkdir(parents=True, exist_ok=True)
        mesh = strip(mesh, keep)
        points = vtk_to_numpy(mesh.GetPoints().GetData()).astype(np.float32)
        p = vtkPoints()
        p.SetData(numpy_to_vtk(points, deep=True))
        mesh.SetPoints(p)
        w = vtkXMLPolyDataWriter()
        w.SetInputData(mesh)
        w.SetFileName(str(path))
        w.SetDataModeToAppended()
        w.EncodeAppendedDataOff()
        w.SetCompressorTypeToZLib()
        w.SetCompressionLevel(9)
        w.SetHeaderTypeToUInt32()
        w.SetIdTypeToInt32()
        if not w.Write():
            raise RuntimeError(f"could not write {path}")
        self.meshes[key] = {"file": f"{key}.vtp", "bytes": path.stat().st_size,
                            "points": mesh.GetNumberOfPoints(), "triangles": mesh.GetNumberOfPolys(),
                            "bounds": [round(v, 4) for v in mesh.GetBounds()]}
        print(f"  {key}: {mesh.GetNumberOfPolys():,} triangles, {path.stat().st_size / 1e6:.2f} MB", flush=True)
        return self.meshes[key]

    def environment(self, key, rgb, **meta):
        path = self.root / "env" / f"{key}.rgbe.gz"
        path.parent.mkdir(parents=True, exist_ok=True)
        height, width = rgb.shape[:2]
        path.write_bytes(gzip.compress(rgbe(rgb).tobytes(), 9, mtime=0))
        self.environments[key] = {"file": f"env/{key}.rgbe.gz", "width": width, "height": height,
                                  "bytes": path.stat().st_size, **meta}
        print(f"  env/{key}: {width}x{height}, {path.stat().st_size / 1e6:.2f} MB", flush=True)


def rgbe(rgb):
    rgb = np.maximum(rgb.astype(np.float64), 0)
    peak = rgb.max(axis=-1)
    mantissa, exponent = np.frexp(peak)
    scale = np.where(peak > 1e-32, mantissa * 256 / np.where(peak > 1e-32, peak, 1), 0)
    out = np.zeros(rgb.shape[:-1] + (4,), dtype=np.uint8)
    out[..., :3] = np.clip(np.floor(rgb * scale[..., None]), 0, 255)
    out[..., 3] = np.where(peak > 1e-32, exponent + 128, 0)
    return out


def read_hdr(path):
    reader = vtkHDRReader()
    reader.SetFileName(str(path))
    reader.Update()
    width, height, _ = reader.GetOutput().GetDimensions()
    return vtk_to_numpy(reader.GetOutput().GetPointData().GetScalars()).reshape(height, width, 3).astype(np.float32)


def downsample(rgb, factor):
    h, w = rgb.shape[:2]
    return rgb[: h - h % factor, : w - w % factor].reshape(h // factor, factor, w // factor, factor, -1).mean(axis=(1, 3))


def blur_environment(hdr, sigma):
    margin = int(math.ceil(3 * sigma))
    padded = np.pad(hdr, ((margin, margin), (0, 0), (0, 0)), mode="reflect")
    height, width = padded.shape[:2]
    fy, fx = np.fft.fftfreq(height), np.fft.rfftfreq(width)
    kernel = np.exp(-2 * math.pi ** 2 * sigma ** 2 * (fy[:, None] ** 2 + fx[None, :] ** 2))
    result = np.fft.irfft2(np.fft.rfft2(padded, axes=(0, 1)) * kernel[..., None], s=(height, width), axes=(0, 1))
    return np.ascontiguousarray(result[margin:-margin], dtype=np.float32)


def environments(out, data):
    studio = read_hdr(data / "pbr-vtk10/studio-small-09-2k.hdr")
    out.environment("studio-small-09", downsample(studio, 2), title="Studio Small 09", gain=0.5,
                    credit="Poly Haven, CC0", source=sha256(data / "pbr-vtk10/studio-small-09-2k.hdr"))
    white = read_hdr(data / "pbr-vtk10/white_studio_01-2k.hdr")
    out.environment("white-studio-01", downsample(white, 2), title="White Studio 01", gain=0.5,
                    credit="Poly Haven, CC0", source=sha256(data / "pbr-vtk10/white_studio_01-2k.hdr"))
    backdrop = blur_environment(downsample(white * 0.5, 4), 2.5) * 2
    out.environment("white-studio-01-backdrop", backdrop, title="White Studio 01, blurred backdrop",
                    gain=1.0, credit="Poly Haven, CC0")
    beach = read_hdr(data / "vtk-testing/Data/spiaggia_di_mondello_1k.hdr")
    out.environment("spiaggia-di-mondello", beach, title="Spiaggia di Mondello", gain=0.6,
                    credit="Poly Haven, CC0, via VTK testing data")
    beach_backdrop = blur_environment(downsample(beach * 0.6, 2), 2.5) * 1.4
    out.environment("spiaggia-di-mondello-backdrop", beach_backdrop, title="Spiaggia di Mondello, blurred backdrop",
                    gain=1.0, credit="Poly Haven, CC0, via VTK testing data")
    studio_backdrop = blur_environment(downsample(studio * 0.5, 4), 2.5) * 1.4
    out.environment("studio-small-09-backdrop", studio_backdrop, title="Studio Small 09, blurred backdrop",
                    gain=1.0, credit="Poly Haven, CC0")


def resized_jpeg(source, target, size, quality=90):
    reader = vtkPNGReader()
    reader.SetFileName(str(source))
    reader.Update()
    width, height, _ = reader.GetOutput().GetDimensions()
    resize = vtkImageResize()
    resize.SetInputConnection(reader.GetOutputPort())
    resize.SetOutputDimensions(min(size, width), min(size, height), 1)
    resize.InterpolateOn()
    writer = vtkJPEGWriter()
    writer.SetInputConnection(resize.GetOutputPort())
    writer.SetQuality(quality)
    writer.ProgressiveOn()
    writer.SetFileName(str(target))
    writer.Write()
    return target.stat().st_size


def helmet(out, data):
    folder = data / "pbr-vtk10/flight-helmet"
    g = json.loads((folder / "FlightHelmet.gltf").read_text())
    buffers = [(folder / b["uri"]).read_bytes() for b in g["buffers"]]
    types = {5120: "i1", 5121: "u1", 5122: "<i2", 5123: "<u2", 5125: "<u4", 5126: "<f4"}
    counts = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}

    def array(index):
        a = g["accessors"][index]
        v = g["bufferViews"][a["bufferView"]]
        dt = np.dtype(types[a["componentType"]])
        n = counts[a["type"]]
        stride = v.get("byteStride", n * dt.itemsize)
        return np.ndarray((a["count"], n), dtype=dt, buffer=buffers[v["buffer"]],
                          offset=v.get("byteOffset", 0) + a.get("byteOffset", 0),
                          strides=(stride, dt.itemsize)).copy()

    def matrix(node):
        if "matrix" in node:
            return np.array(node["matrix"]).reshape(4, 4).T
        x, y, z, w = node.get("rotation", [0, 0, 0, 1])
        r = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                      [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                      [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        m = np.eye(4)
        m[:3, :3] = r @ np.diag(node.get("scale", [1, 1, 1]))
        m[:3, 3] = node.get("translation", [0, 0, 0])
        return m

    textures = {}

    def texture(index, role):
        source = folder / g["images"][g["textures"][index]["source"]]["uri"]
        key = f"helmet/{source.stem}.jpg"
        if key not in textures:
            target = out.root / key
            target.parent.mkdir(parents=True, exist_ok=True)
            size = resized_jpeg(source, target, 1024, 92 if role == "normal" else 88)
            textures[key] = {"file": key, "bytes": size}
        return key

    parts = []

    def visit(index, parent):
        node = g["nodes"][index]
        world = parent @ matrix(node)
        if "mesh" in node:
            for prim in g["meshes"][node["mesh"]]["primitives"]:
                attributes = prim["attributes"]
                material = g["materials"][prim["material"]]
                positions = array(attributes["POSITION"]).astype(np.float64)
                positions = positions @ world[:3, :3].T + world[:3, 3]
                normal_matrix = np.linalg.inv(world[:3, :3]).T
                mesh = vtkPolyData()
                points = vtkPoints()
                points.SetData(numpy_to_vtk(positions.astype(np.float32), deep=True))
                mesh.SetPoints(points)
                faces = array(prim["indices"]).ravel().astype(np.int64)
                cells = vtkCellArray()
                cells.SetData(numpy_to_vtk(np.arange(0, len(faces) + 1, 3, dtype=np.int64), deep=True),
                              numpy_to_vtk(faces, deep=True))
                mesh.SetPolys(cells)
                n = array(attributes["NORMAL"]).astype(np.float64) @ normal_matrix.T
                n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
                normals_array = numpy_to_vtk(n.astype(np.float32), deep=True)
                normals_array.SetName("Normals")
                mesh.GetPointData().SetNormals(normals_array)
                tcoords = numpy_to_vtk(array(attributes["TEXCOORD_0"]).astype(np.float32), deep=True)
                tcoords.SetName("TCoords")
                mesh.GetPointData().SetTCoords(tcoords)
                tangents = vtkPolyDataTangents()
                tangents.SetInputData(mesh)
                mesh = copy(tangents)
                name = material["name"]
                key = f"helmet/{name}"
                out.mesh(key, mesh, keep=("Normals", "TCoords", "Tangents"))
                mr = material.get("pbrMetallicRoughness", {})
                entry = {"mesh": key, "name": name,
                         "color": mr.get("baseColorFactor", [1, 1, 1, 1])[:3],
                         "metallic": mr.get("metallicFactor", 1), "roughness": mr.get("roughnessFactor", 1)}
                if "baseColorTexture" in mr:
                    entry["baseColor"] = texture(mr["baseColorTexture"]["index"], "color")
                if "metallicRoughnessTexture" in mr:
                    orm = mr["metallicRoughnessTexture"]["index"]
                    occlusion = material.get("occlusionTexture", {}).get("index")
                    if occlusion is not None and g["textures"][occlusion]["source"] != g["textures"][orm]["source"]:
                        raise RuntimeError("separate occlusion images are not supported")
                    entry["orm"] = texture(orm, "orm")
                    entry["occlusion"] = occlusion is not None
                if "normalTexture" in material:
                    entry["normal"] = texture(material["normalTexture"]["index"], "normal")
                    entry["normalScale"] = material["normalTexture"].get("scale", 1)
                parts.append(entry)
        for child in node.get("children", []):
            visit(child, world)

    for index in g["scenes"][g.get("scene", 0)]["nodes"]:
        visit(index, np.eye(4))
    out.textures.update(textures)
    return {"parts": parts}


def reconnection(out, data):
    scalars = np.load(data / "pbr-vtk10/prepared/magnetic-reconnection.npy", mmap_mode="r")
    volume = image(np.asarray(scalars, dtype=np.float32))
    surface = contour(volume, 1.0)
    print(f"  full isosurface: {surface.GetNumberOfPolys():,} triangles", flush=True)
    mesh = decimate(surface, 700_000)
    gradient = np.stack(np.gradient(np.asarray(scalars, dtype=np.float32), axis=(2, 1, 0)), axis=-1)
    magnitude = image(np.linalg.norm(gradient, axis=-1).astype(np.float32))
    del gradient
    probe = vtkProbeFilter()
    probe.SetInputData(mesh)
    probe.SetSourceData(magnitude)
    probe.Update()
    values = vtk_to_numpy(probe.GetOutput().GetPointData().GetScalars()).astype(np.float64)
    limit = float(np.percentile(values, 98))
    unit = np.clip(values / limit, 0, 1)
    palette = np.array([[.267, .005, .329], [.230, .322, .546], [.128, .567, .551], [.369, .789, .383], [.993, .906, .144]])
    rgb = np.uint8(np.stack([np.interp(unit, np.linspace(0, 1, 5), palette[:, c]) for c in range(3)], axis=1) * 255)
    colors = numpy_to_vtk(rgb, deep=True)
    colors.SetName("GradientMagnitudeRGB")
    mesh.GetPointData().SetScalars(colors)
    out.mesh("reconnection/isosurface", mesh, keep=("Normals", "GradientMagnitudeRGB"))
    return {"isovalue": 1.0, "fullTriangles": surface.GetNumberOfPolys(), "gradientLimit": limit}


def tooth(out, data):
    reader = vtkNrrdReader()
    reader.SetFileName(str(data / "vtk-testing/Data/tooth.nhdr"))
    reader.Update()
    volume = reader.GetOutput()
    stats = {}
    for name, value, target in [("enamel", 550, 220_000), ("dentine", 1050, 160_000)]:
        surface = contour(volume, value, 30)
        stats[name] = {"isovalue": value, "fullTriangles": surface.GetNumberOfPolys()}
        out.mesh(f"tooth/{name}", decimate(surface, target))
    return stats


def scan_volume(data, name, dims):
    raw = np.fromfile(data / f"deep-framebuffer/{name}.raw", dtype=np.uint8)
    if raw.size != dims[0] * dims[1] * dims[2]:
        raise RuntimeError(f"unexpected size for {name}")
    cast = vtkImageCast()
    cast.SetInputData(image(raw.reshape(dims[2], dims[1], dims[0])))
    cast.SetOutputScalarTypeToFloat()
    return cast


def scan(out, data, name, dims, values, targets, lobster=False):
    cast = scan_volume(data, name, dims)
    stats = []
    for i, value in enumerate(values):
        sigma = 0.65 if lobster and i == 1 else 1.0
        g = vtkImageGaussianSmooth()
        g.SetInputConnection(cast.GetOutputPort())
        g.SetStandardDeviations(sigma, sigma, sigma)
        g.SetRadiusFactors(2, 2, 2)
        port = g.GetOutputPort()
        if lobster and i == 1:
            resize = vtkImageResize()
            resize.SetInputConnection(port)
            interpolator = vtkImageInterpolator()
            interpolator.SetInterpolationModeToCubic()
            resize.SetInterpolator(interpolator)
            resize.SetResizeMethodToMagnificationFactors()
            resize.SetMagnificationFactors(2, 2, 2)
            resize.BorderOff()
            port = resize.GetOutputPort()
        surface = contour(port, value)
        if lobster:
            c = vtkPolyDataConnectivityFilter()
            c.SetInputData(surface)
            if i == 0:
                c.SetExtractionModeToLargestRegion()
            else:
                c.SetExtractionModeToClosestPointRegion()
                c.SetClosestPoint(139, 140, 88)
            clean = vtkCleanPolyData()
            clean.SetInputConnection(c.GetOutputPort())
            surface = copy(clean)
        stats.append({"isovalue": value, "fullTriangles": surface.GetNumberOfPolys()})
        out.mesh(f"{name.replace('boston_', '')}/surface-{i}", decimate(surface, targets[i]))
    return {"surfaces": stats}


def canonical_ct(data, anatomy):
    """Read the CT with VTK and match the canonical RAS grid of the prepared masks."""
    def read(path):
        r = vtkNIFTIImageReader()
        r.SetFileName(str(path))
        r.Update()
        w, h, d = r.GetOutput().GetDimensions()
        return vtk_to_numpy(r.GetOutput().GetPointData().GetScalars()).reshape(d, h, w), r

    reference = np.load(data / "pbr-vtk10/prepared/heart.npy") > 0
    heart, _ = read(data / "pbr-vtk10/totalseg-s0011/segmentations/heart.nii.gz")
    heart = heart > 0
    match = None
    for axes in [(0, 1, 2), (0, 2, 1), (1, 0, 2), (1, 2, 0), (2, 0, 1), (2, 1, 0)]:
        moved = heart.transpose(axes)
        if moved.shape != reference.shape:
            continue
        for flips in np.ndindex(2, 2, 2):
            candidate = moved[tuple(slice(None, None, -1) if f else slice(None) for f in flips)]
            if np.array_equal(candidate, reference):
                match = (axes, flips)
                break
        if match:
            break
    if match is None:
        raise RuntimeError("could not match the CT grid to the prepared masks")
    ct, _ = read(data / "pbr-vtk10/totalseg-s0011/ct.nii.gz")
    axes, flips = match
    ct = ct.transpose(axes)[tuple(slice(None, None, -1) if f else slice(None) for f in flips)]
    return np.ascontiguousarray(ct, dtype=np.float32), {"axes": list(axes), "flips": list(flips)}


def binary_opening(mask):
    shape = mask.shape
    padded = np.pad(mask, 1)
    eroded = np.ones(shape, dtype=bool)
    for z, y, x in np.ndindex(3, 3, 3):
        eroded &= padded[z:z + shape[0], y:y + shape[1], x:x + shape[2]]
    padded = np.pad(eroded, 1)
    opened = np.zeros(shape, dtype=bool)
    for z, y, x in np.ndindex(3, 3, 3):
        opened |= padded[z:z + shape[0], y:y + shape[1], x:x + shape[2]]
    return opened


def torso(out, data):
    presets = REPO / "demos/pbr-vtk10/presets"
    anatomy = json.loads((presets / "anatomy.json").read_text())
    materials = json.loads((presets / "tissue-materials.json").read_text())
    skin = json.loads((presets / "skin-envelope.json").read_text())
    spacing, origin = anatomy["spacing_xyz"], anatomy["origin_xyz"]
    targets = {"skeleton": 420_000, "liver": 70_000, "lung_left": 70_000, "lung_right": 70_000,
               "heart": 45_000, "aorta": 30_000, "spleen": 25_000, "kidney_left": 25_000, "kidney_right": 25_000}
    stats = {}
    for name in materials["structures"]:
        mask = np.load(data / f"pbr-vtk10/prepared/{name}.npy")
        surface = contour(image(mask, spacing, origin), 0.5, 60, 0.04)
        if name == "skeleton":
            plane = vtkPlane()
            plane.SetOrigin(0, 170, 0)
            plane.SetNormal(0, 1, 0)
            clip = vtkClipPolyData()
            clip.SetInputData(surface)
            clip.SetClipFunction(plane)
            clip.InsideOutOn()
            surface = copy(clip)
        stats[name] = {"fullTriangles": surface.GetNumberOfPolys()}
        out.mesh(f"torso/{name}", decimate(surface, targets[name]))
    ct, orientation = canonical_ct(data, anatomy)
    body = binary_opening(ct > skin["method"]["isovalue_hu"])
    edges = vtkFlyingEdges3D()
    edges.SetInputData(image(body.astype(np.uint8), spacing, origin))
    edges.SetValue(0, 0.5)
    edges.ComputeNormalsOff()
    edges.ComputeGradientsOff()
    x, z = body.shape[2] // 2, body.shape[0] // 2
    anterior = np.flatnonzero(body[z, :, x])
    seed = np.array(origin) + np.array([x, int(anterior[-1]), z]) * spacing
    connectivity = vtkPolyDataConnectivityFilter()
    connectivity.SetInputConnection(edges.GetOutputPort())
    connectivity.SetExtractionModeToClosestPointRegion()
    connectivity.SetClosestPoint(*seed)
    clean = vtkCleanPolyData()
    clean.SetInputConnection(connectivity.GetOutputPort())
    clean.PointMergingOff()
    envelope = smooth(copy(clean), skin["method"]["smoothing_iterations"], skin["method"]["sinc_passband"])
    stats["skin"] = {"fullTriangles": envelope.GetNumberOfPolys(), "orientation": orientation}
    envelope = decimate(envelope, 160_000)
    positions = vtk_to_numpy(envelope.GetPoints().GetData())
    z0 = origin[2]
    z1 = z0 + (anatomy["dimensions_xyz"][2] - 1) * spacing[2]
    fade = np.clip(np.minimum((positions[:, 2] - z0) / skin["material"]["opacity_fade_mm"]["inferior"],
                              (z1 - positions[:, 2]) / skin["material"]["opacity_fade_mm"]["superior"]), 0, 1)
    rgba = np.full((len(fade), 4), 255, dtype=np.uint8)
    rgba[:, :3] = np.rint(255 * np.array(skin["material"]["color_srgb"])).astype(np.uint8)
    rgba[:, 3] = np.rint(255 * fade * fade * (3 - 2 * fade)).astype(np.uint8)
    colors = numpy_to_vtk(rgba, deep=True)
    colors.SetName("SkinDisplayRGBA")
    envelope.GetPointData().SetScalars(colors)
    out.mesh("torso/skin", envelope, keep=("Normals", "SkinDisplayRGBA"))
    return {"structures": stats, "materials": materials["structures"], "skin": skin["material"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--data", type=Path, default=os.environ.get("VTK_DEMO_DATA", "~/Data/SampleData/vtk-demos"))
    parser.add_argument("--out", type=Path, default=REPO / "docs/live/data")
    parser.add_argument("--scenes", nargs="+", choices=SCENES, default=list(SCENES))
    args = parser.parse_args()
    data = args.data.expanduser().resolve()
    root = args.out.expanduser().resolve()
    root.mkdir(parents=True, exist_ok=True)
    manifest_path = root / "manifest.json"
    manifest = json.loads(manifest_path.read_text()) if manifest_path.exists() else {}
    out = Output(root)
    out.meshes = manifest.get("meshes", {})
    out.textures = manifest.get("textures", {})
    out.environments = manifest.get("environments", {})
    details = manifest.get("scenes", {})
    jobs = {
        "environments": lambda: environments(out, data),
        "helmet": lambda: helmet(out, data),
        "reconnection": lambda: reconnection(out, data),
        "tooth": lambda: tooth(out, data),
        "teapot": lambda: scan(out, data, "boston_teapot", (256, 256, 178), (50, 65), (260_000, 200_000), True),
        "bonsai": lambda: scan(out, data, "bonsai", (256, 256, 256), (35, 100), (300_000, 260_000)),
        "engine": lambda: scan(out, data, "engine", (256, 256, 128), (60, 160), (260_000, 260_000)),
        "torso": lambda: torso(out, data),
    }
    for name in args.scenes:
        start = time.time()
        print(f"{name}", flush=True)
        result = jobs[name]()
        if result is not None:
            details[name] = result
        print(f"  done in {time.time() - start:.1f} s", flush=True)
    manifest = {"generator": "site/live/prepare.py", "vtk": vtkVersion.GetVTKVersionFull(),
                "meshes": dict(sorted(out.meshes.items())), "textures": dict(sorted(out.textures.items())),
                "environments": out.environments, "scenes": details}
    manifest_path.write_text(json.dumps(manifest, indent=1) + "\n")
    total = sum(p.stat().st_size for p in root.rglob("*") if p.is_file())
    print(f"wrote {manifest_path} ({total / 1e6:.1f} MB total)")


if __name__ == "__main__":
    main()
