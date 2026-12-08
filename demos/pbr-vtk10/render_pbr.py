"""Render native PBR figures from simulation, medical and textured asset data."""
import argparse,hashlib,json,os,time
from pathlib import Path
import numpy as np
from PIL import Image
# Import the preferred rendering backend before the OpenGL factory registrations.
import vtkmodules.vtkRenderingWebGPU
import vtkmodules.vtkRenderingOpenGL2
from vtkmodules.util.numpy_support import numpy_to_vtk,vtk_to_numpy
from vtkmodules.vtkCommonCore import vtkPoints,vtkVersion
from vtkmodules.vtkCommonDataModel import vtkPolyData,vtkCellArray,vtkImageData
from vtkmodules.vtkCommonMath import vtkMatrix4x4
from vtkmodules.vtkFiltersCore import vtkFlyingEdges3D,vtkPolyDataNormals,vtkPolyDataTangents,vtkWindowedSincPolyDataFilter
from vtkmodules.vtkIOImage import vtkHDRReader,vtkNrrdReader,vtkPNGWriter
from vtkmodules.vtkRenderingCore import vtkRenderer,vtkRenderWindow,vtkActor,vtkPolyDataMapper,vtkLight,vtkTexture,vtkWindowToImageFilter
ROOT=Path(os.environ['VTK_PBR_WORK']);CACHE=Path(os.environ['VTK_DEMO_DATA'])/'pbr-vtk10';DATA=json.loads((ROOT/'evidence/datasets.json').read_text());SCRIPT=Path(__file__).read_bytes()
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def img(a,spacing=(1,1,1)):
 a=np.ascontiguousarray(a);out=vtkImageData();out.SetDimensions(*a.shape[2::-1]);out.SetSpacing(*spacing);n=a.shape[-1] if a.ndim==4 else 1;v=numpy_to_vtk(a.reshape(-1,n) if n>1 else a.ravel(),deep=True);out.GetPointData().SetScalars(v);return out

def texture(a,srgb=False):
 a=np.asarray(a)
 if a.shape[-1]==3:
  alpha=np.full(a.shape[:2]+(1,),255 if a.dtype==np.uint8 else 1,dtype=a.dtype);a=np.concatenate([a,alpha],axis=-1)
 image=img(a[None,...]);t=vtkTexture();t.SetColorModeToDirectScalars();t.SetInputData(image);t.InterpolateOn();t.MipmapOn();t.SetUseSRGBColorSpace(srgb);return t

def contour(image,value,smooth=0):
 f=vtkFlyingEdges3D();f.SetInputData(image);f.SetValue(0,value);f.ComputeNormalsOn();f.ComputeGradientsOn();f.Update();out=f.GetOutput()
 if smooth:
  s=vtkWindowedSincPolyDataFilter();s.SetInputData(out);s.SetNumberOfIterations(smooth);s.SetPassBand(.08);s.NormalizeCoordinatesOn();s.BoundarySmoothingOff();s.FeatureEdgeSmoothingOff();s.Update();out=s.GetOutput()
 n=vtkPolyDataNormals();n.SetInputData(out);n.ConsistencyOn();n.SplittingOff();n.Update();result=vtkPolyData();result.DeepCopy(n.GetOutput());return result

def actor(mesh,color=(.7,.7,.7),metal=0,rough=.35):
 mapper=vtkPolyDataMapper();mapper.SetInputData(mesh);mapper.ScalarVisibilityOff();a=vtkActor();a.SetMapper(mapper);p=a.GetProperty();p.SetInterpolationToPBR();p.SetColor(*color);p.SetMetallic(metal);p.SetRoughness(rough);return a

def gltf_actors():
 folder=CACHE/'flight-helmet';g=json.loads((folder/'FlightHelmet.gltf').read_text());buffers=[(folder/b['uri']).read_bytes() for b in g['buffers']];types={5120:'i1',5121:'u1',5122:'<i2',5123:'<u2',5125:'<u4',5126:'<f4'};counts={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}
 def array(index):
  a=g['accessors'][index];v=g['bufferViews'][a['bufferView']];dt=np.dtype(types[a['componentType']]);n=counts[a['type']];stride=v.get('byteStride',n*dt.itemsize);return np.ndarray((a['count'],n),dtype=dt,buffer=buffers[v['buffer']],offset=v.get('byteOffset',0)+a.get('byteOffset',0),strides=(stride,dt.itemsize)).copy()
 images={};textures={}
 def pixels(index):
  image_index=g['textures'][index]['source']
  if image_index not in images:images[image_index]=np.asarray(Image.open(folder/g['images'][image_index]['uri']).convert('RGB'))
  return images[image_index]
 def tex(index,srgb=False):
  key=(index,srgb)
  if key not in textures:textures[key]=texture(pixels(index),srgb)
  return textures[key]
 def matrix(node):
  if 'matrix' in node:return np.array(node['matrix']).reshape(4,4).T
  x,y,z,w=node.get('rotation',[0,0,0,1]);r=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]]);m=np.eye(4);m[:3,:3]=r@np.diag(node.get('scale',[1,1,1]));m[:3,3]=node.get('translation',[0,0,0]);return m
 result=[]
 def visit(index,parent):
  node=g['nodes'][index];world=parent@matrix(node)
  if 'mesh' in node:
   for prim in g['meshes'][node['mesh']]['primitives']:
    assert prim.get('mode',4)==4;at=prim['attributes'];points=vtkPoints();points.SetData(numpy_to_vtk(array(at['POSITION']),deep=True));mesh=vtkPolyData();mesh.SetPoints(points);faces=array(prim['indices']).ravel().astype(np.int64);cells=vtkCellArray();cells.SetData(numpy_to_vtk(np.arange(0,len(faces)+1,3,dtype=np.int64),deep=True),numpy_to_vtk(faces,deep=True));mesh.SetPolys(cells)
    if 'NORMAL' in at:mesh.GetPointData().SetNormals(numpy_to_vtk(array(at['NORMAL']),deep=True))
    if 'TEXCOORD_0' in at:mesh.GetPointData().SetTCoords(numpy_to_vtk(array(at['TEXCOORD_0']),deep=True))
    tangent=vtkPolyDataTangents();tangent.SetInputData(mesh);tangent.Update();m=vtkPolyData();m.DeepCopy(tangent.GetOutput());a=actor(m);material=g['materials'][prim['material']];assert material.get('alphaMode','OPAQUE')=='OPAQUE';p=a.GetProperty();mr=material.get('pbrMetallicRoughness',{});p.SetColor(*mr.get('baseColorFactor',[1,1,1,1])[:3]);p.SetMetallic(mr.get('metallicFactor',1));p.SetRoughness(mr.get('roughnessFactor',1))
    if 'baseColorTexture' in mr:p.SetBaseColorTexture(tex(mr['baseColorTexture']['index'],True))
    if 'metallicRoughnessTexture' in mr:
     rgb=pixels(mr['metallicRoughnessTexture']['index']).copy()
     if 'occlusionTexture' in material:
      ao=pixels(material['occlusionTexture']['index']);assert ao.shape==rgb.shape;rgb[...,0]=ao[...,0]
     else:rgb[...,0]=255
     p.SetORMTexture(texture(rgb))
    if 'normalTexture' in material:p.SetNormalTexture(tex(material['normalTexture']['index']));p.SetNormalScale(material['normalTexture'].get('scale',1))
    if 'emissiveTexture' in material:p.SetEmissiveTexture(tex(material['emissiveTexture']['index'],True));p.SetEmissiveFactor(*material.get('emissiveFactor',[0,0,0]))
    mat=vtkMatrix4x4()
    for y in range(4):
     for x in range(4):mat.SetElement(y,x,world[y,x])
    a.SetUserMatrix(mat);result.append(a)
  for child in node.get('children',[]):visit(child,world)
 for index in g['scenes'][g.get('scene',0)]['nodes']:visit(index,np.eye(4))
 return result

class Scene:
 def __init__(self,args):
  self.args=args;self.refs=[];self.actors=[];self.records=[];self.errors=[];self.renderer=vtkRenderer();self.renderer.SetBackground(.018,.026,.04);self.renderer.AutomaticLightCreationOff();self.window=vtkRenderWindow();self.window.AddRenderer(self.renderer);self.window.SetSize(900,675);self.window.SetMultiSamples(4);self.window.SetShowWindow(False);self.window.SetUseOffScreenBuffers(True);self.window.AddObserver('ErrorEvent',lambda obj,event,message=None:self.errors.append(str(message or obj.GetClassName())))
  expected='vtkWebGPURenderWindow' if args.backend=='webgpu' else 'vtkOpenGLRenderWindow';assert self.window.IsA(expected),self.window.GetClassName();self.environment('studio')
 def environment(self,name):
  file=DATA['studio']['inputs'][0]['file'] if name=='studio' else DATA['outdoor']['inputs'][0]['file'];reader=vtkHDRReader();reader.SetFileName(file);reader.Update();a=vtk_to_numpy(reader.GetOutput().GetPointData().GetScalars());w,h,_=reader.GetOutput().GetDimensions();gain=.5 if name=='studio' else .6;tex=texture(a.reshape(h,w,3)*gain);self.environment_texture=tex;self.renderer.SetEnvironmentTexture(tex,False);self.renderer.UseImageBasedLightingOn();self.renderer.UseSphericalHarmonicsOn();self.refs.extend([reader,tex]);self.env={'file':file,'sha256':sha(Path(file)),'radiance_multiplier':gain,'linear_input':True}
 def add(self,a):self.renderer.AddActor(a);self.actors.append(a)
 def lights(self):
  for position,color,intensity in [((1,2,3),(1,.95,.88),.9),((-2,.7,1),(.65,.78,1),.4)]:
   light=vtkLight();light.SetLightTypeToSceneLight();light.SetPosition(*position);light.SetFocalPoint(0,0,0);light.SetColor(*color);light.SetIntensity(intensity);self.renderer.AddLight(light);self.refs.append(light)
 def render(self):self.window.Render();self.window.WaitForCompletion();assert not self.errors,self.errors
 def pixels(self):
  f=vtkWindowToImageFilter();f.SetInput(self.window);f.ReadFrontBufferOff();f.SetInputBufferTypeToRGB();f.ShouldRerenderOff();f.Update();w,h,_=f.GetOutput().GetDimensions();return f,np.flipud(vtk_to_numpy(f.GetOutput().GetPointData().GetScalars()).reshape(h,w,3)).copy()
 def fit(self,direction,up=(0,1,0)):
  cam=self.renderer.GetActiveCamera();cam.SetPosition(*direction);cam.SetViewUp(*up);cam.ParallelProjectionOn();self.renderer.ResetCamera();self.renderer.ResetCameraClippingRange();self.render();_,a=self.pixels();mask=np.any(np.abs(a.astype(float)-np.array(self.renderer.GetBackground())*255)>15,axis=-1);yy,xx=np.where(mask);assert len(xx)>100
  # Center projected visible content, then fit it inside the image with margin.
  self.renderer.SetWorldPoint(*cam.GetFocalPoint(),1);self.renderer.WorldToDisplay();z=self.renderer.GetDisplayPoint()[2];self.renderer.SetDisplayPoint((xx.min()+xx.max())/2,a.shape[0]-1-(yy.min()+yy.max())/2,z);self.renderer.DisplayToWorld();p=self.renderer.GetWorldPoint();shift=np.array(p[:3])/p[3]-np.array(cam.GetFocalPoint());cam.SetPosition(*(np.array(cam.GetPosition())+shift));cam.SetFocalPoint(*(np.array(cam.GetFocalPoint())+shift));fraction=max((xx.max()-xx.min()+1)/a.shape[1],(yy.max()-yy.min()+1)/a.shape[0]);cam.SetParallelScale(cam.GetParallelScale()*fraction/.84);self.renderer.ResetCameraClippingRange()
 def camera(self):
  c=self.renderer.GetActiveCamera();return {k:getattr(c,'Get'+v)() for k,v in [('position','Position'),('focal_point','FocalPoint'),('view_up','ViewUp'),('parallel_scale','ParallelScale'),('clipping_range','ClippingRange')]}
 def capture(self,name):
  self.window.SetSize(self.args.width,self.args.height);self.render();f,a=self.pixels();path=self.args.output/(name+'.png');writer=vtkPNGWriter();writer.SetFileName(str(path));writer.SetInputConnection(f.GetOutputPort());writer.Write();mask=np.any(np.abs(a.astype(float)-np.array(self.renderer.GetBackground())*255)>15,axis=-1);assert mask.mean()>.015,(name,mask.mean())
  materials=[]
  for actor in self.actors:
   p=actor.GetProperty();mesh=actor.GetMapper().GetInput();materials.append({'points':mesh.GetNumberOfPoints(),'triangles':mesh.GetNumberOfPolys(),'mapper':actor.GetMapper().GetClassName(),'interpolation':p.GetInterpolationAsString(),'metallic':p.GetMetallic(),'roughness':p.GetRoughness(),'coat_strength':p.GetCoatStrength(),'coat_roughness':p.GetCoatRoughness(),'anisotropy':p.GetAnisotropy(),'anisotropy_rotation':p.GetAnisotropyRotation(),'opacity':p.GetOpacity(),'color':p.GetColor()})
  self.records.append({'name':name,'file':str(path),'sha256':sha(path),'pixels':[a.shape[1],a.shape[0]],'visible_fraction':float(mask.mean()),'camera':self.camera(),'environment':self.env,'materials':materials,'pbr_debug_view':self.renderer.GetPBRDebugView() if self.args.backend=='webgpu' else None});print('Captured',name,flush=True)
 def finish(self,processing):
  self.args.output.joinpath('render_pbr.py').write_bytes(SCRIPT);runtime=Path(os.environ['VTK_WEBGPU_LIBRARY']);meta={'scene':self.args.scene,'backend':self.args.backend,'renderer':self.renderer.GetClassName(),'render_window':self.window.GetClassName(),'capabilities':self.window.ReportCapabilities(),'vtk_version':vtkVersion.GetVTKSourceVersion(),'capture_build':os.environ.get('VTK_DIR'),'source_commit':os.environ.get('VTK_SOURCE_COMMIT'),'runtime':str(runtime),'runtime_sha256':sha(runtime),'script_sha256':hashlib.sha256(SCRIPT).hexdigest(),'dataset_manifest_sha256':sha(ROOT/'evidence/datasets.json'),'records':self.records,'processing':processing,'errors':self.errors};self.args.output.joinpath('captures.json').write_text(json.dumps(meta,indent=2)+'\n');self.window.Finalize()

def main():
 p=argparse.ArgumentParser();p.add_argument('--scene',choices=['simulation','tooth','helmet'],required=True);p.add_argument('--backend',choices=['webgpu','opengl'],default='webgpu');p.add_argument('--output',type=Path,required=True);p.add_argument('--quick',action='store_true');args=p.parse_args();args.width,args.height=(1000,750) if args.quick else (4096,3072);args.output.mkdir(parents=True,exist_ok=True);scene=Scene(args);processing={}
 if args.scene=='simulation':
  a=np.load(DATA['simulation']['inputs'][0]['file']);mesh=contour(img(a),1.0);subject=actor(mesh,(.88,.36,.08),.55,.42);scene.add(subject);scene.lights();scene.fit((900,-1200,950),(0,0,1));processing={'isovalue':1.0,'input_shape_zyx':list(a.shape),'smoothing_iterations':0,'scalar_units':'unspecified by archive'}
  renderer=scene.renderer;environment=scene.environment_texture;example_actor=subject
  # BEGIN BLOG SNIPPET
  material=example_actor.GetProperty()
  material.SetInterpolationToPBR()
  material.SetMetallic(0.55)
  material.SetRoughness(0.42)
  material.SetCoatStrength(0.6)
  material.SetCoatRoughness(0.08)
  renderer.SetEnvironmentTexture(environment,False)
  renderer.UseImageBasedLightingOn()
  # END BLOG SNIPPET
  material.SetCoatStrength(0)
  for rough in [.12,.42,.8]:material.SetRoughness(rough);scene.capture('roughness-'+str(rough).replace('.','-'))
  gradient=vtk_to_numpy(mesh.GetPointData().GetArray('Gradients'));magnitude=np.linalg.norm(gradient,axis=1);limit=float(np.percentile(magnitude,98));unit=np.clip(magnitude/limit,0,1);palette=np.array([[.267,.005,.329],[.230,.322,.546],[.128,.567,.551],[.369,.789,.383],[.993,.906,.144]]);rgb=np.uint8(np.stack([np.interp(unit,np.linspace(0,1,5),palette[:,c]) for c in range(3)],axis=1)*255);colors=numpy_to_vtk(rgb,deep=True);colors.SetName('GradientMagnitudeRGB');mesh.GetPointData().SetScalars(colors);subject.GetMapper().SetColorModeToDirectScalars();subject.GetMapper().ScalarVisibilityOn();material.SetColor(1,1,1);material.SetMetallic(0);material.SetRoughness(.45);scene.capture('scalar-colored-surface');processing['color_field']={'name':'magnitude of original simulation-scalar gradient','range':[0,limit],'saturation':'98th percentile, linear mapping, values above range use the final color','palette':palette.tolist()}
 elif args.scene=='tooth':
  r=vtkNrrdReader();r.SetFileName(DATA['tooth']['inputs'][0]['file']);r.Update();im=r.GetOutput();shell=actor(contour(im,550,30),(.91,.86,.74),0,.42);core=actor(contour(im,1050,30),(.94,.9,.8),0,.28);scene.add(shell);scene.lights();scene.fit((130,-500,50),(0,0,1));scene.renderer.SetEnvironmentUp(0,0,1);scene.renderer.SetEnvironmentRight(1,0,0);processing={'thresholds':[550,1050],'smoothing':'30 iterations windowed-sinc, passband .08; for display','input_dimensions':im.GetDimensions(),'spacing':im.GetSpacing(),'region_meaning':'Intensity-defined surfaces, not supplied tissue labels'}
  for strength in [0,.5,1]:shell.GetProperty().SetCoatStrength(strength);shell.GetProperty().SetCoatRoughness(.08);scene.capture('coat-'+str(strength).replace('.','-'))
  shell.GetProperty().SetOpacity(.22);shell.GetProperty().SetColor(.58,.29,.12);scene.add(core);scene.capture('shell-and-core')
 else:
  actors=gltf_actors()
  for a in actors:scene.add(a)
  scene.lights();scene.fit((1.2,.5,2.4));processing={'asset':'FlightHelmet','uv_convention':'glTF original UVs; original image top row stored at VTK t=0','tangents':'vtkPolyDataTangents','ORM':'R from occlusion, G/B from metallic-roughness; R=1 when occlusion absent','node_transforms':'glTF world transforms retained'};scene.capture('textured-helmet')
  if args.backend=='opengl':
   reference=json.loads((ROOT/'figures/native/helmet-webgpu/captures.json').read_text())['records'][0]['camera'];c=scene.renderer.GetActiveCamera();c.SetPosition(*reference['position']);c.SetFocalPoint(*reference['focal_point']);c.SetViewUp(*reference['view_up']);c.SetParallelScale(reference['parallel_scale']);c.SetClippingRange(*reference['clipping_range']);scene.capture('matched-helmet')
  if args.backend=='webgpu':
   for name,mode in [('normal',2),('roughness',3)]:scene.renderer.SetPBRDebugView(mode);scene.capture('debug-'+name)
   scene.renderer.SetPBRDebugView(0)
   scene.environment('outdoor');scene.capture('outdoor-helmet');scene.environment('studio')
   for a in actors:
    prop=a.GetProperty();prop.RemoveTexture('albedoTex');prop.RemoveTexture('materialTex');prop.SetColor(.62,.69,.76);prop.SetMetallic(1);prop.SetRoughness(.3)
   for value in [0,.85]:
    for a in actors:a.GetProperty().SetAnisotropy(value)
    scene.capture('anisotropy-'+str(value).replace('.','-'))
 scene.finish(processing)
if __name__=='__main__':main()
