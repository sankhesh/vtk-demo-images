"""One HDR-lit torso with literature-informed surface reflection parameters.

Liver and water indices have specific references in tissue-materials.json.
Colors, roughness, other indices and film coverage are appearance assumptions.
This is a local surface BRDF, without tissue subsurface light transport.
"""
import os
import argparse
import json
import math
from pathlib import Path

import numpy as np
import nibabel as nib
from vtkmodules.vtkCommonDataModel import vtkPlane, vtkPolyData
from vtkmodules.vtkFiltersCore import (
    vtkCleanPolyData, vtkClipPolyData, vtkFlyingEdges3D,
    vtkPolyDataConnectivityFilter, vtkPolyDataNormals, vtkTriangleFilter,
    vtkWindowedSincPolyDataFilter,
)
from vtkmodules.vtkRenderingCore import vtkSkybox
from vtkmodules.util.numpy_support import vtk_to_numpy, numpy_to_vtk

import render_pbr as common

ROOT = Path(os.environ['VTK_PBR_WORK'])
DRIVER = Path(__file__).read_bytes()


def blur_environment(hdr, sigma):
    """Gaussian low-pass in linear radiance; wrap longitude, reflect latitude."""
    margin = int(math.ceil(3*sigma))
    padded = np.pad(hdr, ((margin, margin), (0, 0), (0, 0)), mode='reflect')
    height, width = padded.shape[:2]
    fy, fx = np.fft.fftfreq(height), np.fft.rfftfreq(width)
    kernel = np.exp(-2*math.pi**2*sigma**2*(fy[:, None]**2+fx[None, :]**2))
    result = np.fft.irfft2(np.fft.rfft2(padded, axes=(0, 1))*kernel[..., None],
                           s=(height, width), axes=(0, 1))
    return np.ascontiguousarray(result[margin:-margin], dtype=np.float32)


def surface(image):
    edges = vtkFlyingEdges3D()
    edges.SetInputData(image)
    edges.SetValue(0, 0.5)
    edges.ComputeNormalsOff()
    edges.ComputeGradientsOff()
    smooth = vtkWindowedSincPolyDataFilter()
    smooth.SetInputConnection(edges.GetOutputPort())
    smooth.SetNumberOfIterations(60)
    smooth.SetPassBand(0.04)
    smooth.NormalizeCoordinatesOn()
    smooth.BoundarySmoothingOff()
    smooth.FeatureEdgeSmoothingOff()
    normals = vtkPolyDataNormals()
    normals.SetInputConnection(smooth.GetOutputPort())
    normals.ConsistencyOn()
    normals.SplittingOff()
    normals.Update()
    result = vtkPolyData()
    result.DeepCopy(normals.GetOutput())
    return result


def ambient_visibility(mesh, occupancy, own_bit, anatomy):
    """Approximate mutual ambient occlusion using supplied anatomical masks.

    Cosine-weighted hemisphere samples check other structures within 40 mm.
    Own-label intersections are excluded, so this estimates contact occlusion
    between structures, rather than self-shadowing or full light transport.
    """
    points = vtk_to_numpy(mesh.GetPoints().GetData()).astype(np.float32)
    normals = vtk_to_numpy(mesh.GetPointData().GetNormals()).astype(np.float32)
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-8)
    axis = np.zeros_like(normals)
    axis[:, 2] = 1
    axis[np.abs(normals[:, 2]) > .8] = (1, 0, 0)
    tangent = np.cross(normals, axis)
    tangent /= np.maximum(np.linalg.norm(tangent, axis=1, keepdims=True), 1e-8)
    bitangent = np.cross(normals, tangent)
    origin = np.array(anatomy['origin_xyz'], dtype=np.float32)
    spacing = np.array(anatomy['spacing_xyz'], dtype=np.float32)
    dimensions = np.array(anatomy['dimensions_xyz'])
    hits = np.zeros(len(points), dtype=np.float32)
    other_bits = np.uint16(0xFFFF ^ own_bit)
    for i in range(16):
        radius = math.sqrt((i+.5)/16)
        phi = i*math.pi*(3-math.sqrt(5))
        direction = (radius*math.cos(phi)*tangent + radius*math.sin(phi)*bitangent
                     + math.sqrt(1-radius**2)*normals)
        blocked = np.zeros(len(points), dtype=bool)
        for distance in [2.5, 5, 9, 16, 27, 40]:
            ijk = np.rint((points + direction*distance - origin)/spacing).astype(np.int32)
            valid = np.all((ijk >= 0) & (ijk < dimensions), axis=1)
            sample = ijk[valid]
            blocked[valid] |= (occupancy[sample[:, 2], sample[:, 1], sample[:, 0]] & other_bits) != 0
        hits += blocked
    visibility = 1 - .75*hits/16
    # Smooth the sampled field along mesh edges, without changing geometry.
    faces = vtk_to_numpy(mesh.GetPolys().GetConnectivityArray()).reshape(-1, 3)
    left = np.concatenate([faces[:, 0], faces[:, 1], faces[:, 2]])
    right = np.concatenate([faces[:, 1], faces[:, 2], faces[:, 0]])
    count = np.bincount(left, minlength=len(points)) + np.bincount(right, minlength=len(points))
    for _ in range(3):
        total = (np.bincount(left, weights=visibility[right], minlength=len(points))
                 + np.bincount(right, weights=visibility[left], minlength=len(points)))
        visibility = .5*visibility + .5*np.divide(total, count, out=visibility.copy(), where=count>0)
    return visibility.astype(np.float32)


def binary_opening(mask):
    """A 3-voxel cubic opening removes thin connections/artifacts, on-grid."""
    shape = mask.shape
    padded = np.pad(mask, 1)
    eroded = np.ones(shape, dtype=bool)
    for z,y,x in np.ndindex(3,3,3):
        eroded &= padded[z:z+shape[0], y:y+shape[1], x:x+shape[2]]
    padded = np.pad(eroded, 1)
    opened = np.zeros(shape, dtype=bool)
    for z,y,x in np.ndindex(3,3,3):
        opened |= padded[z:z+shape[0], y:y+shape[1], x:x+shape[2]]
    return opened


def skin_surface(anatomy, settings):
    """Extract the outer body contour from the CT, excluding disconnected props."""
    source = settings['source_ct']
    assert common.sha(Path(source['file'])) == source['sha256']
    image = nib.as_closest_canonical(nib.load(source['file']))
    assert list(image.shape) == anatomy['dimensions_xyz']
    assert np.allclose(image.affine[:3, :3], np.diag(anatomy['spacing_xyz']))
    assert np.allclose(image.affine[:3, 3], anatomy['origin_xyz'])
    values = np.ascontiguousarray(image.get_fdata(dtype=np.float32).transpose(2,1,0))
    body_mask = binary_opening(values > settings['method']['isovalue_hu'])
    ct = common.img(body_mask.astype(np.uint8), anatomy['spacing_xyz'])
    ct.SetOrigin(*anatomy['origin_xyz'])
    edges = vtkFlyingEdges3D()
    edges.SetInputData(ct)
    edges.SetValue(0, .5)
    edges.ComputeNormalsOff()
    edges.ComputeGradientsOff()
    # A thin scan table can have more surface cells than the patient. Seed the
    # component at the anterior body border of the central CT slice instead.
    x, z = image.shape[0]//2, image.shape[2]//2
    anterior = np.flatnonzero(body_mask[z, :, x])
    if not len(anterior):raise ValueError('No body envelope at the central CT slice/midline')
    y = int(anterior[-1])
    seed = np.array(anatomy['origin_xyz']) + np.array([x,y,z])*anatomy['spacing_xyz']
    body = vtkPolyDataConnectivityFilter()
    body.SetInputConnection(edges.GetOutputPort())
    body.SetExtractionModeToClosestPointRegion()
    body.SetClosestPoint(*seed)
    clean = vtkCleanPolyData()
    clean.SetInputConnection(body.GetOutputPort())
    clean.PointMergingOff()
    smooth = vtkWindowedSincPolyDataFilter()
    smooth.SetInputConnection(clean.GetOutputPort())
    smooth.SetNumberOfIterations(settings['method']['smoothing_iterations'])
    smooth.SetPassBand(settings['method']['sinc_passband'])
    smooth.NormalizeCoordinatesOn()
    smooth.BoundarySmoothingOff()
    smooth.FeatureEdgeSmoothingOff()
    normals = vtkPolyDataNormals()
    normals.SetInputConnection(smooth.GetOutputPort())
    normals.ConsistencyOn()
    normals.SplittingOff()
    normals.Update()
    mesh = vtkPolyData()
    mesh.DeepCopy(normals.GetOutput())
    assert mesh.GetNumberOfPolys() > 10000
    return mesh, {'seed_xyz':seed.tolist(), 'bounds_xyz':list(mesh.GetBounds()),
                  'all_isosurface_polygons':edges.GetOutput().GetNumberOfPolys(),
                  'selected_polygons':mesh.GetNumberOfPolys()}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--quick', action='store_true')
    parser.add_argument('--no-occlusion', action='store_true', help='Control render with mutual ambient occlusion disabled')
    parser.add_argument('--skin', action='store_true', help='Add a translucent CT-derived body envelope')
    args = parser.parse_args()
    args.width, args.height = (864, 1152) if args.quick else (3072, 4096)
    args.backend, args.scene = 'webgpu', 'skin-torso' if args.skin else 'tissue-torso'
    args.output.mkdir(parents=True, exist_ok=True)
    anatomy = json.loads((ROOT / 'evidence/human-body.json').read_text())
    materials = json.loads((ROOT / 'evidence/tissue-materials.json').read_text())
    studio = json.loads((ROOT / 'evidence/tissue-studio.json').read_text())
    scene = common.Scene(args)
    reader = common.vtkHDRReader()
    reader.SetFileName(studio['inputs'][0]['file'])
    reader.Update()
    width, height, _ = reader.GetOutput().GetDimensions()
    hdr = vtk_to_numpy(reader.GetOutput().GetPointData().GetScalars()).reshape(height, width, 3)
    environment = common.texture(hdr*studio['radiance_multiplier'])
    scene.renderer.SetEnvironmentTexture(environment, False)
    scene.renderer.UseImageBasedLightingOn()
    scene.environment_texture = environment
    scene.refs.extend([reader, environment])
    scene.env = {'file':studio['inputs'][0]['file'], 'sha256':common.sha(Path(studio['inputs'][0]['file'])),
                 'radiance_multiplier':studio['radiance_multiplier'], 'linear_input':True}
    scene.renderer.SetEnvironmentUp(0, 0, 1)
    rotation = math.radians(175)
    scene.renderer.SetEnvironmentRight(math.cos(rotation), math.sin(rotation), 0)
    arrays = {name:np.load(anatomy['arrays'][name]['file']) for name in materials['structures']}
    occupancy = np.zeros(next(iter(arrays.values())).shape, dtype=np.uint16)
    y = anatomy['origin_xyz'][1] + np.arange(occupancy.shape[1])*anatomy['spacing_xyz'][1]
    for index, (name, data) in enumerate(arrays.items()):
        solid = data > 0
        if name == 'skeleton':solid[:, y>170, :] = False
        occupancy[solid] |= np.uint16(1 << index)
    ao_pixels = np.zeros((2, 256, 3), dtype=np.uint8)
    ao_pixels[:, :, 0] = np.arange(256, dtype=np.uint8)
    ao_pixels[:, :, 1] = 255
    ao_texture = common.texture(ao_pixels)
    ao_texture.RepeatOff()
    scene.refs.append(ao_texture)
    structures, visibility_stats = {}, {}
    for index, (name, style) in enumerate(materials['structures'].items()):
        image = common.img(arrays[name], anatomy['spacing_xyz'])
        image.SetOrigin(*anatomy['origin_xyz'])
        mesh = surface(image)
        if name == 'skeleton':
            plane = vtkPlane()
            plane.SetOrigin(0, 170, 0)
            plane.SetNormal(0, 1, 0)
            clip = vtkClipPolyData()
            clip.SetInputData(mesh)
            clip.SetClipFunction(plane)
            clip.InsideOutOn()
            clip.Update()
            result = vtkPolyData()
            result.DeepCopy(clip.GetOutput())
            mesh = result
        triangles = vtkTriangleFilter()
        triangles.SetInputData(mesh)
        triangles.Update()
        mesh = vtkPolyData()
        mesh.DeepCopy(triangles.GetOutput())
        visibility = (np.ones(mesh.GetNumberOfPoints(), dtype=np.float32) if args.no_occlusion
                      else ambient_visibility(mesh, occupancy, 1 << index, anatomy))
        tcoords = np.column_stack([visibility, np.full(len(visibility), .5, dtype=np.float32)])
        mesh.GetPointData().SetTCoords(numpy_to_vtk(tcoords, deep=True))
        visibility_stats[name] = {'min':float(visibility.min()), 'max':float(visibility.max()),
                                  'mean':float(visibility.mean()), 'points':len(visibility)}
        actor = common.actor(mesh, style['color_srgb'], style['metallic'], style['roughness'])
        prop = actor.GetProperty()
        prop.SetBaseIOR(style['base_ior'])
        prop.SetCoatIOR(style['coat_ior'])
        prop.SetCoatStrength(style['coat_strength'])
        prop.SetCoatRoughness(style['coat_roughness'])
        prop.SetCoatColor(*style['coat_color'])
        prop.SetOpacity(style['opacity'])
        prop.SetORMTexture(ao_texture)
        scene.add(actor)
        structures[name] = actor
    skin = None
    if args.skin:
        skin_settings = json.loads((ROOT / 'evidence/skin-envelope.json').read_text())
        style = skin_settings['material']
        envelope, skin_selection = skin_surface(anatomy, skin_settings)
        # Fade the display envelope at the incomplete scan limits, without
        # modifying its geometry or the underlying organ colors/materials.
        positions = vtk_to_numpy(envelope.GetPoints().GetData())
        z0 = anatomy['origin_xyz'][2]
        z1 = z0 + (anatomy['dimensions_xyz'][2]-1)*anatomy['spacing_xyz'][2]
        fade = np.minimum((positions[:, 2]-z0)/style['opacity_fade_mm']['inferior'],
                          (z1-positions[:, 2])/style['opacity_fade_mm']['superior'])
        fade = np.clip(fade, 0, 1)
        rgba = np.full((len(fade), 4), 255, dtype=np.uint8)
        rgba[:, :3] = np.rint(255*np.array(style['color_srgb'])).astype(np.uint8)
        rgba[:, 3] = np.rint(255*fade*fade*(3-2*fade)).astype(np.uint8)
        colors = numpy_to_vtk(rgba, deep=True)
        colors.SetName('SkinDisplayRGBA')
        envelope.GetPointData().SetScalars(colors)
        skin = common.actor(envelope, style['color_srgb'],
                            style['metallic'], style['roughness'])
        skin.GetMapper().SetColorModeToDirectScalars()
        skin.GetMapper().ScalarVisibilityOn()
        prop = skin.GetProperty()
        prop.SetBaseIOR(style['base_ior'])
        prop.SetCoatIOR(style['coat_ior'])
        prop.SetCoatStrength(style['coat_strength'])
        prop.SetCoatRoughness(style['coat_roughness'])
        prop.SetOpacity(style['opacity'])
        prop.SetBackfaceCulling(style['backface_culling'])
        scene.add(skin)
        structures['skin'] = skin
        scene.renderer.UseDeepFramebufferTransparencyOn()
    # HDR environment only: no direct lights or automatic headlight.
    scene.fit((420, 1800, 380), (0, 0, 1))
    camera = scene.renderer.GetActiveCamera()
    camera.SetParallelScale(camera.GetParallelScale() * 0.93)
    # Perspective gives the anatomical surfaces a more useful sense of depth.
    # Start from the fitted parallel framing, keeping a modest perspective angle.
    direction = np.array(camera.GetPosition()) - np.array(camera.GetFocalPoint())
    direction /= np.linalg.norm(direction)
    camera.ParallelProjectionOff()
    camera.SetViewAngle(24)
    distance = camera.GetParallelScale() / math.tan(math.radians(12))
    camera.SetPosition(*(np.array(camera.GetFocalPoint()) + direction * distance))
    scene.renderer.ResetCameraClippingRange()
    # Fit and record the subject before adding the unbounded environment prop.
    scene.window.SetSize(args.width, args.height)
    scene.render()
    _, pixels = scene.pixels()
    mask = np.any(np.abs(pixels.astype(float) - np.array(scene.renderer.GetBackground())*255) > 15, axis=-1)
    yy, xx = np.where(mask)
    bounds = [int(xx.min()), int(yy.min()), int(xx.max())+1, int(yy.max())+1]
    assert bounds[0] > 5 and bounds[1] > 5 and bounds[2] < args.width-5 and bounds[3] < args.height-5
    # Keep the sharp HDR for IBL. Only its visible background is defocused;
    # filtering is in linear radiance, with longitude wrapping at the seam.
    source = scene.environment_texture.GetInput()
    width, height, _ = source.GetDimensions()
    hdr = vtk_to_numpy(source.GetPointData().GetScalars()).reshape(height, width, 4)
    blurred = blur_environment(hdr, 10)
    # A one-stop display lift keeps the defocused studio backdrop light.
    # Lighting/reflection radiance stays unchanged; this is a backdrop control.
    blurred[..., :3] *= 2
    background = common.texture(blurred)
    skybox = vtkSkybox()
    assert skybox.GetClassName() == 'vtkWebGPUSkybox'
    skybox.SetProjectionToSphere()
    skybox.SetTexture(background)
    skybox.GammaCorrectOn()
    scene.renderer.AddActor(skybox)
    scene.refs.extend([background, skybox])
    scene.capture('skin-torso' if args.skin else 'tissue-torso')
    record = scene.records[-1]
    for material, (name, actor) in zip(record['materials'], structures.items()):
        prop = actor.GetProperty()
        material.update(structure=name, base_ior=prop.GetBaseIOR(),
                        visible=bool(actor.GetVisibility()), backface_culling=bool(prop.GetBackfaceCulling()),
                        coat_ior=prop.GetCoatIOR(), coat_color=prop.GetCoatColor(),
                        orm_texture=prop.GetTexture('materialTex') is not None,
                        occlusion_strength=prop.GetOcclusionStrength(),
                        base_layer_reflectance=prop.ComputeReflectanceOfBaseLayer(),
                        coat_air_f0=((prop.GetCoatIOR()-1)/(prop.GetCoatIOR()+1))**2)
    up, right = [0., 0., 0.], [0., 0., 0.]
    scene.renderer.GetEnvironmentUp(up)
    scene.renderer.GetEnvironmentRight(right)
    record.update(image_based_lighting=bool(scene.renderer.GetUseImageBasedLighting()),
                  environment_up=up, environment_right=right,
                  direct_lights=scene.renderer.GetLights().GetNumberOfItems(),
                  automatic_lights=bool(scene.renderer.GetAutomaticLightCreation()),
                  projection='perspective', view_angle=camera.GetViewAngle(),
                  deep_framebuffer_transparency=bool(scene.renderer.GetUseDeepFramebufferTransparency()),
                  subject_bbox_pixels=bounds, subject_visible_fraction=float(mask.mean()),
                  background={'class':skybox.GetClassName(), 'type':'same HDR environment, linear-radiance Gaussian blur',
                              'sigma_source_pixels':10, 'gamma_correct':bool(skybox.GetGammaCorrect()),
                              'rotation_degrees':175, 'display_exposure_ev':1})
    processing = {
        'dataset': 'TotalSegmentator 2.0.1, s0011',
        'dataset_provenance_sha256': common.sha(ROOT / 'evidence/human-body.json'),
        'material_provenance_sha256': common.sha(ROOT / 'evidence/tissue-materials.json'),
        'studio_provenance_sha256': common.sha(ROOT / 'evidence/tissue-studio.json'),
        'mesh_extraction': {'isovalue': 0.5, 'sinc_iterations': 60, 'sinc_passband': 0.04,
                            'normals': 'Recomputed from smoothed geometry',
                            'image_resampling': False,
                            'cutaway': 'Skeleton only: retain RAS Y <= 170 mm, no cap geometry; lungs and organs uncut.'},
        'appearance': materials['description'],
        'limitations': materials['limitations'],
        'ambient_occlusion': {'enabled':not args.no_occlusion, 'method':'Mutual mask visibility, 16 cosine-weighted hemisphere rays, 2.5 to 40 mm, 3 mesh-edge smoothing passes; ORM red channel',
                              'visibility_floor':.25, 'structures':visibility_stats,
                              'limitations':'Approximate local occlusion between structures only, not runtime SSAO, self-shadowing or full light transport'},
        'lighting': f"{studio['name']} HDR only, radiance multiplier {studio['radiance_multiplier']}, rotation 175 degrees, no punctual lights",
        'background': 'Same HDR environment through native vtkWebGPUSkybox, with linear-radiance Gaussian blur and +1 EV display lift for the visible backdrop only',
    }
    if args.skin:
        processing['skin_envelope'] = {'provenance_sha256':common.sha(ROOT / 'evidence/skin-envelope.json'),
                                       'method':skin_settings['method'], 'material':skin_settings['material'],
                                       'selection':skin_selection,
                                       'display_alpha_range':list(map(int, [rgba[:,3].min(), rgba[:,3].max()])),
                                       'display_rgb_8bit':list(map(int, rgba[0,:3])),
                                       'occlusion':skin_settings['occlusion'], 'limitations':skin_settings['limitations']}
        # Same-camera control, saved outside production figures. The transparent
        # envelope is the only visibility change; the organ materials stay fixed.
        production = args.output
        args.output = ROOT / 'verification' / ('skin-torso-preview-control' if args.quick else 'skin-torso-control')
        args.output.mkdir(parents=True, exist_ok=True)
        skin.SetVisibility(False)
        scene.capture('skin-off')
        control = scene.records.pop()
        control['skin_visible'] = False
        processing['skin_control'] = control
        skin.SetVisibility(True)
        args.output = production
    scene.finish(processing)
    path = args.output / 'captures.json'
    meta = json.loads(path.read_text())
    meta.update(driver='render_tissue_torso.py', driver_sha256=common.sha(Path(__file__)))
    (args.output / 'render_tissue_torso.py').write_bytes(DRIVER)
    for name in ['human-body.json', 'tissue-materials.json', 'tissue-studio.json'] + (['skin-envelope.json'] if args.skin else []):
        (args.output / name).write_bytes((ROOT / 'evidence' / name).read_bytes())
    path.write_text(json.dumps(meta, indent=2) + '\n')


if __name__ == '__main__':
    main()
