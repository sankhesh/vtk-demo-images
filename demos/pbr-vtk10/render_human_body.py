"""Human torso PBR: controlled IBL, reflection and context comparisons."""
import os
import argparse,hashlib,json
from pathlib import Path
import numpy as np
import render_pbr as common
from vtkmodules.vtkCommonDataModel import vtkPlane,vtkPolyData
from vtkmodules.vtkFiltersCore import vtkClipPolyData,vtkPolyDataNormals
ROOT=Path(os.environ['VTK_PBR_WORK']);DRIVER=Path(__file__).read_bytes()

def main():
 parser=argparse.ArgumentParser();parser.add_argument('--output',type=Path,required=True);parser.add_argument('--quick',action='store_true');args=parser.parse_args();args.width,args.height=(1000,750) if args.quick else (4096,3072);args.backend='webgpu';args.scene='human-body';args.output.mkdir(parents=True,exist_ok=True)
 entry=json.loads((ROOT/'evidence/human-body.json').read_text());scene=common.Scene(args);scene.renderer.SetEnvironmentUp(0,0,1);scene.renderer.SetEnvironmentRight(1,0,0)
 styles={
 'skeleton':((.88,.85,.76),.42,.12,1),
 'heart':((.65,.095,.075),.28,.7,1),
 'liver':((.60,.255,.08),.3,.55,1),
 'kidney_left':((.5,.12,.16),.3,.6,1),
 'kidney_right':((.5,.12,.16),.3,.6,1),
 'spleen':((.38,.12,.26),.32,.6,1),
 'aorta':((.90,.26,.11),.28,.25,1),
 'lung_left':((.34,.62,.74),.4,.2,1),
 'lung_right':((.34,.62,.74),.4,.2,1)}
 structures={}
 for name,(color,rough,coat,opacity) in styles.items():
  data=np.load(entry['arrays'][name]['file']);image=common.img(data,entry['spacing_xyz']);image.SetOrigin(*entry['origin_xyz']);mesh=common.contour(image,.5,30)
  # Discard interpolated binary-mask normals after smoothing. Recompute from
  # the display mesh so highlights follow the smoothed surface geometry.
  mesh.GetPointData().SetNormals(None);mesh.GetCellData().SetNormals(None);normals=vtkPolyDataNormals();normals.SetInputData(mesh);normals.ConsistencyOn();normals.SplittingOff();normals.Update();clean=vtkPolyData();clean.DeepCopy(normals.GetOutput());mesh=clean
  if name in ['skeleton','lung_left','lung_right']:
   plane=vtkPlane();plane.SetOrigin(0,170,0);plane.SetNormal(0,1,0);clip=vtkClipPolyData();clip.SetInputData(mesh);clip.SetClipFunction(plane);clip.InsideOutOn();clip.Update();clipped=vtkPolyData();clipped.DeepCopy(clip.GetOutput());mesh=clipped
  actor=common.actor(mesh,color,0,rough);p=actor.GetProperty();p.SetCoatStrength(coat);p.SetCoatRoughness(.12);p.SetOpacity(opacity);scene.add(actor);structures[name]=actor
 scene.lights();scene.fit((650,1600,600),(0,0,1));named=list(styles)
 def capture(name):
  scene.capture(name);record=scene.records[-1]
  for material,structure in zip(record['materials'],named):material['structure']=structure;material['visible']=bool(structures[structure].GetVisibility())
  up=[0.,0.,0.];right=[0.,0.,0.];scene.renderer.GetEnvironmentUp(up);scene.renderer.GetEnvironmentRight(right)
  record['image_based_lighting']=bool(scene.renderer.GetUseImageBasedLighting());record['environment_up']=up;record['environment_right']=right
 scene.renderer.UseImageBasedLightingOff();capture('direct-lights')
 scene.renderer.UseImageBasedLightingOn();capture('studio-ibl')
 scene.environment('outdoor');capture('outdoor-ibl')
 scene.environment('studio')
 # Separate the IBL terms with the actual renderer debug modes. Direct lights
 # stay present; the selected mode determines which contribution is displayed.
 for name,mode in [('diffuse-ibl',scene.renderer.PBR_DEBUG_VIEW_DIFFUSE_IBL),('specular-ibl',scene.renderer.PBR_DEBUG_VIEW_SPECULAR_IBL)]:
  scene.renderer.SetPBRDebugView(mode);capture(name)
 scene.renderer.SetPBRDebugView(scene.renderer.PBR_DEBUG_VIEW_NONE)
 # An additional view makes the anatomical material assignments legible.
 for name in ['skeleton','lung_left','lung_right']:structures[name].SetVisibility(False)
 capture('organ-detail')
 processing={'dataset':'TotalSegmentator 2.0.1, s0011','dataset_provenance':str(ROOT/'evidence/human-body.json'),'dataset_provenance_sha256':common.sha(ROOT/'evidence/human-body.json'),'structures':named,'mesh_extraction':{'binary_isovalue':.5,'sinc_iterations':30,'context_cutaway':{'structures':['skeleton','lung_left','lung_right'],'retain':'RAS Y <= 170 mm','method':'vtkClipPolyData, no cap geometry'},'normals':'Recomputed from smoothed geometry, discarding binary-mask gradient normals','sinc_passband':.08,'image_resampling':False},'display_materials':'All dielectric, metallic=0. Colors, roughness, coat and surface opacity are illustrative settings, not measured tissue optics.','anatomical_coverage':'Human torso and proximal limbs within the supplied CT extent; not a whole-body scan','environment_basis':{'up':[0,0,1],'right':[1,0,0]},'source_grid':{'dimensions_xyz':entry['dimensions_xyz'],'spacing_xyz':entry['spacing_xyz'],'origin_xyz':entry['origin_xyz'],'coordinates':'RAS'}}
 scene.finish(processing);path=args.output/'captures.json';meta=json.loads(path.read_text());meta.update(driver='render_human_body.py',driver_sha256=hashlib.sha256(DRIVER).hexdigest());(args.output/'render_human_body.py').write_bytes(DRIVER);(args.output/'human-body.json').write_bytes((ROOT/'evidence/human-body.json').read_bytes());path.write_text(json.dumps(meta,indent=2)+'\n')
if __name__=='__main__':main()
