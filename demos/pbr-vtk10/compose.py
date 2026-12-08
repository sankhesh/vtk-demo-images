"""Assemble labeled blog figures from unchanged native 4K captures."""
import json,os,shutil,textwrap
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw,ImageFont
ROOT=Path(os.environ['VTK_PBR_WORK']);NATIVE=ROOT/'figures/native';FIG=Path(os.environ['OUT']);WEB=ROOT/'web';REPORT=[]
def font(n):return ImageFont.truetype(os.environ.get('VTK_DEMO_FONT','/System/Library/Fonts/Supplemental/Arial.ttf'),n)
def pic(path):return Image.open(path).convert('RGB')
def union_crop(paths):
 boxes=[]
 for p in paths:
  a=np.asarray(pic(p));mask=np.any(np.abs(a.astype(np.int16)-np.array([5,7,10]))>18,axis=-1);yy,xx=np.where(mask);boxes.append((int(xx.min()),int(yy.min()),int(xx.max())+1,int(yy.max())+1))
 w,h=pic(paths[0]).size;return (max(0,min(b[0] for b in boxes)-90),max(0,min(b[1] for b in boxes)-90),min(w,max(b[2] for b in boxes)+90),min(h,max(b[3] for b in boxes)+90))
def compose(name,title,panels,common_crop=True):
 paths=[NATIVE/p for _,p in panels];crop=union_crop(paths) if common_crop else None;tile=1000;gap=28;margin=36;w=margin*2+tile*len(paths)+gap*(len(paths)-1);h=1200;out=Image.new('RGB',(w,h),'#0a1420');draw=ImageDraw.Draw(out);draw.text((margin,24),title,font=font(76),fill='#e1edf5')
 boxes=[]
 for i,((label,_),path) in enumerate(zip(panels,paths)):
  x=margin+i*(tile+gap);draw.multiline_text((x,132),'\n'.join(textwrap.wrap(label,23)),font=font(72),fill='#a8c0ce',spacing=5);im=pic(path);box=crop if common_crop else union_crop([path]);boxes.append(box);im=im.crop(box);im.thumbnail((tile,900),Image.Resampling.LANCZOS);out.paste(im,(x+(tile-im.width)//2,280+(900-im.height)//2))
 file=FIG/(name+'.png');out.save(file,compress_level=5);preview=out.copy();preview.thumbnail((2200,2200));preview.save(WEB/(name+'.jpg'),quality=95,subsampling=0);proof=out.copy();proof.thumbnail((700,10000));proof.save(ROOT/'verification'/('700px-'+name+'.jpg'),quality=95)
 REPORT.append({'name':name,'figure':str(file.relative_to(FIG)),'panels':len(paths),'font_pixels_at_700px':72*700/w,'crop_box':crop,'common_crop':common_crop,'panel_crop_boxes':boxes,'sources':[str(p.relative_to(ROOT)) for p in paths]})
def main():
 WEB.mkdir(exist_ok=True)
 compose('00-hero','Physically based materials in VTK WebGPU',[('Simulation surface','simulation-webgpu/scalar-colored-surface.png'),('CT-derived tooth','tooth-webgpu/coat-1.png'),('Textured flight helmet','helmet-webgpu/textured-helmet.png')],False)
 compose('01-roughness','One isosurface, three roughness values',[(str(v),'simulation-webgpu/roughness-'+str(v).replace('.','-')+'.png') for v in [.12,.42,.8]])
 compose('02-coat','A separate clear-coat response',[(f'Coat strength {v}','tooth-webgpu/coat-'+str(v).replace('.','-')+'.png') for v in [0,.5,1]])
 compose('03-lighting','Same materials, different environment',[('Studio Small 09','helmet-webgpu/textured-helmet.png'),('Spiaggia di Mondello','helmet-webgpu/outdoor-helmet.png')])
 compose('04-textures','Inspect the inputs to the shading',[('Shaded material','helmet-webgpu/textured-helmet.png'),('Normal debug view','helmet-webgpu/debug-normal.png'),('Roughness debug view','helmet-webgpu/debug-roughness.png')])
 compose('05-anisotropy','Direction matters to a brushed material',[('Anisotropy 0','helmet-webgpu/anisotropy-0.png'),('Anisotropy 0.85','helmet-webgpu/anisotropy-0-85.png')])
 compose('06-backends','Familiar VTK materials, two backends',[('OpenGL','helmet-opengl/matched-helmet.png'),('WebGPU','helmet-webgpu/textured-helmet.png')])
 compose('07-human-body','A human torso, from supplied CT masks',[('Cutaway context','human-body-webgpu/studio-ibl.png'),('Organs, closer crop','human-body-webgpu/organ-detail.png')],False)
 compose('08-human-lighting','Human anatomy under different lighting',[('Direct lights only','human-body-webgpu/direct-lights.png'),('Direct + studio IBL','human-body-webgpu/studio-ibl.png'),('Direct + outdoor IBL','human-body-webgpu/outdoor-ibl.png')])
 compose('09-human-ibl-components','Inspect the environment lighting',[('Shaded material','human-body-webgpu/studio-ibl.png'),('Diffuse IBL debug','human-body-webgpu/diffuse-ibl.png'),('Specular IBL debug','human-body-webgpu/specular-ibl.png')])
 # A standalone portrait: preserve the native pixels and let the article
 # caption explain its material references, without an overlaid title.
 for name,path in [('10-tissue-torso','tissue-torso-webgpu/tissue-torso.png'),('11-skin-torso','skin-torso-webgpu/skin-torso.png')]:
  source=NATIVE/path;file=FIG/(name+'.png');shutil.copy2(source,file);im=pic(source);im.thumbnail((1800,2400),Image.Resampling.LANCZOS);im.save(WEB/(name+'.jpg'),quality=95,subsampling=0);im.thumbnail((700,10000),Image.Resampling.LANCZOS);im.save(ROOT/'verification'/('700px-'+name+'.jpg'),quality=95)
  REPORT.append({'name':name,'figure':str(file.relative_to(FIG)),'panels':1,'has_labels':False,'font_pixels_at_700px':None,'crop_box':None,'common_crop':True,'panel_crop_boxes':[None],'sources':[str(source.relative_to(ROOT))]})
 for name,path in [('tooth-layers','tooth-webgpu/shell-and-core.png'),('simulation-color','simulation-webgpu/scalar-colored-surface.png'),('helmet','helmet-webgpu/textured-helmet.png')]:
  im=pic(NATIVE/path);im.thumbnail((2000,2000));im.save(WEB/(name+'.jpg'),quality=95)
 assert all(r['panels']<=3 and (not r.get('has_labels',True) or r['font_pixels_at_700px']>=15) for r in REPORT)
 (ROOT/'verification/figure-layouts.json').write_text(json.dumps(REPORT,indent=2)+'\n');contact=Image.new('RGB',(1400,350*len(REPORT)),'#071019');d=ImageDraw.Draw(contact)
 for i,row in enumerate(REPORT):
  im=pic(FIG/row['figure']);im.thumbnail((1400,315));contact.paste(im,((1400-im.width)//2,i*350+30));d.text((12,i*350+8),row['name'],font=font(16),fill='white')
 contact.save(ROOT/'verification/contact-sheet.jpg',quality=94);print(f'Composed {len(REPORT)} comparison/hero layouts and 700-pixel proofs.')
if __name__=='__main__':main()
