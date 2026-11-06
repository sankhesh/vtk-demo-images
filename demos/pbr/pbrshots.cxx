// Generates presentation-quality PBR images with VTK's WebGPU backend.
#include "vtkActor.h"
#include "vtkCamera.h"
#include "vtkHDRReader.h"
#include "vtkImageFlip.h"
#include "vtkImageShiftScale.h"
#include "vtkJPEGReader.h"
#include "vtkLight.h"
#include "vtkNew.h"
#include "vtkObjectFactory.h"
#include "vtkPNGReader.h"
#include "vtkPNGWriter.h"
#include "vtkPLYReader.h"
#include "vtkPolyDataMapper.h"
#include "vtkPolyDataNormals.h"
#include "vtkPolyDataTangents.h"
#include "vtkProperty.h"
#include "vtkRenderWindow.h"
#include "vtkRenderer.h"
#include "vtkSkybox.h"
#include "vtkSphereSource.h"
#include "vtkCubeSource.h"
#include "vtkTexture.h"
#include "vtkTextureMapToSphere.h"
#include "vtkTriangleFilter.h"
#include "vtkWindowToImageFilter.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
std::string DataRoot = []() {
  const char* root = std::getenv("VTK_DEMO_DATA");
  const char* home = std::getenv("HOME");
  const std::string base =
    root ? root : std::string(home ? home : ".") + "/Data/SampleData/vtk-demos";
  return base + "/vtk-testing/";
}();
std::string OutDir;

std::string D(const std::string& rel)
{
  return DataRoot + rel;
}

vtkSmartPointer<vtkTexture> MakeCubemap(bool mipmap = true)
{
  vtkNew<vtkTexture> cubemap;
  cubemap->CubeMapOn();
  cubemap->UseSRGBColorSpaceOn();
  cubemap->SetMipmap(mipmap);
  cubemap->InterpolateOn();
  const char* faces[6] = { "Data/skybox/posx.jpg", "Data/skybox/negx.jpg", "Data/skybox/posy.jpg",
    "Data/skybox/negy.jpg", "Data/skybox/posz.jpg", "Data/skybox/negz.jpg" };
  for (int i = 0; i < 6; ++i)
  {
    vtkNew<vtkJPEGReader> jpg;
    jpg->SetFileName(D(faces[i]).c_str());
    vtkNew<vtkImageFlip> flip;
    flip->SetInputConnection(jpg->GetOutputPort());
    flip->SetFilteredAxis(1);
    cubemap->SetInputConnection(i, flip->GetOutputPort());
  }
  return cubemap;
}

vtkSmartPointer<vtkTexture> MakeHDR(double exposure = 1.0)
{
  vtkNew<vtkHDRReader> reader;
  reader->SetFileName(D("Data/spiaggia_di_mondello_1k.hdr").c_str());
  vtkNew<vtkImageShiftScale> stop;
  stop->SetInputConnection(reader->GetOutputPort());
  stop->SetScale(exposure);
  stop->SetOutputScalarTypeToFloat();
  vtkNew<vtkTexture> texture;
  texture->SetColorModeToDirectScalars();
  texture->MipmapOn();
  texture->InterpolateOn();
  texture->SetInputConnection(stop->GetOutputPort());
  return texture;
}

vtkSmartPointer<vtkTexture> LoadPNG(const std::string& rel, bool srgb)
{
  vtkNew<vtkPNGReader> reader;
  reader->SetFileName(D(rel).c_str());
  vtkNew<vtkTexture> texture;
  if (srgb)
  {
    texture->UseSRGBColorSpaceOn();
  }
  texture->InterpolateOn();
  texture->MipmapOn();
  texture->SetInputConnection(reader->GetOutputPort());
  return texture;
}

vtkSmartPointer<vtkRenderWindow> MakeWindow(vtkRenderer* ren, int w, int h)
{
  vtkNew<vtkRenderWindow> win;
  win->SetSize(w, h);
  win->SetMultiSamples(8);
  win->ShowWindowOff();
  win->UseOffScreenBuffersOn();
  win->AddRenderer(ren);
  return win;
}

void Save(vtkRenderWindow* win, const std::string& name)
{
  win->Render();
  vtkNew<vtkWindowToImageFilter> w2i;
  w2i->SetInput(win);
  w2i->SetScale(1);
  w2i->ReadFrontBufferOff();
  w2i->Update();
  const std::string path = OutDir + "/" + name;
  vtkNew<vtkPNGWriter> writer;
  writer->SetFileName(path.c_str());
  writer->SetInputConnection(w2i->GetOutputPort());
  writer->Write();
  std::cout << "wrote " << path << std::endl;
}

// A triangulated sphere carrying normals and tangents, for anisotropy and normal maps.
vtkSmartPointer<vtkPolyDataMapper> SphereMapper(bool tangents)
{
  vtkNew<vtkSphereSource> sphere;
  sphere->SetRadius(0.44);
  sphere->SetThetaResolution(160);
  sphere->SetPhiResolution(160);
  vtkNew<vtkPolyDataMapper> mapper;
  if (tangents)
  {
    vtkNew<vtkTextureMapToSphere> uv;
    uv->SetInputConnection(sphere->GetOutputPort());
    uv->PreventSeamOff();
    vtkNew<vtkTriangleFilter> tri;
    tri->SetInputConnection(uv->GetOutputPort());
    vtkNew<vtkPolyDataTangents> tan;
    tan->SetInputConnection(tri->GetOutputPort());
    mapper->SetInputConnection(tan->GetOutputPort());
  }
  else
  {
    mapper->SetInputConnection(sphere->GetOutputPort());
  }
  return mapper;
}

//------------------------------------------------------------------------------
// 1. Metal and dielectric reference grid: five materials against a roughness sweep.
void MaterialGrid()
{
  vtkNew<vtkRenderer> ren;
  auto cubemap = MakeCubemap();
  ren->SetEnvironmentTexture(cubemap, true);
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOff();

  vtkNew<vtkSkybox> skybox;
  skybox->SetTexture(MakeCubemap(false));
  ren->AddActor(skybox);

  struct Material
  {
    double color[3];
    double metallic;
  };
  // Measured base colors for gold, copper, aluminium and iron, then a dielectric.
  const Material materials[5] = { { { 1.000, 0.766, 0.336 }, 1.0 },
    { { 0.955, 0.638, 0.538 }, 1.0 }, { { 0.913, 0.922, 0.924 }, 1.0 },
    { { 0.560, 0.570, 0.580 }, 1.0 }, { { 0.800, 0.120, 0.140 }, 0.0 } };

  auto mapper = SphereMapper(false);
  const int cols = 6;
  for (int row = 0; row < 5; ++row)
  {
    for (int col = 0; col < cols; ++col)
    {
      vtkNew<vtkActor> actor;
      actor->SetMapper(mapper);
      actor->SetPosition(col, 4 - row, 0.0);
      auto* p = actor->GetProperty();
      p->SetInterpolationToPBR();
      p->SetColor(
        materials[row].color[0], materials[row].color[1], materials[row].color[2]);
      p->SetMetallic(materials[row].metallic);
      p->SetRoughness(0.03 + col * (0.92 / (cols - 1)));
      ren->AddActor(actor);
    }
  }

  auto win = MakeWindow(ren, 1920, 1600);
  auto* cam = ren->GetActiveCamera();
  cam->SetPosition(2.5, 2.0, 12.0);
  cam->SetFocalPoint(2.5, 2.0, 0.0);
  cam->SetViewUp(0.0, 1.0, 0.0);
  cam->SetViewAngle(25.5);
  Save(win, "pbr-material-grid.png");
}

//------------------------------------------------------------------------------
// 2. Clear coat: a dielectric base under a varnish layer of growing strength.
void ClearCoat()
{
  vtkNew<vtkRenderer> ren;
  auto hdr = MakeHDR();
  ren->SetEnvironmentTexture(hdr);
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();

  vtkNew<vtkSkybox> skybox;
  skybox->SetProjection(vtkSkybox::Sphere);
  skybox->SetFloorRight(0.0, 0.0, 1.0);
  skybox->SetTexture(hdr);
  ren->AddActor(skybox);

  auto mapper = SphereMapper(false);
  const int cols = 5;
  const int rows = 3;
  for (int row = 0; row < rows; ++row)
  {
    for (int col = 0; col < cols; ++col)
    {
      vtkNew<vtkActor> actor;
      actor->SetMapper(mapper);
      actor->SetPosition(col, rows - 1 - row, 0.0);
      auto* p = actor->GetProperty();
      p->SetInterpolationToPBR();
      p->SetColor(0.035, 0.045, 0.09);
      p->SetMetallic(0.0);
      p->SetRoughness(0.85);
      // Columns lay on more varnish, rows roughen it: bare matte paint to a wet lacquer.
      p->SetCoatStrength(col / static_cast<double>(cols - 1));
      p->SetCoatRoughness(row * 0.14);
      p->SetCoatColor(1.0, 1.0, 1.0);
      ren->AddActor(actor);
    }
  }

  auto win = MakeWindow(ren, 1920, 1240);
  auto* cam = ren->GetActiveCamera();
  cam->SetPosition(2.0, 1.0, 7.6);
  cam->SetFocalPoint(2.0, 1.0, 0.0);
  cam->SetViewUp(0.0, 1.0, 0.0);
  cam->SetViewAngle(27.0);
  Save(win, "pbr-clear-coat.png");
}

//------------------------------------------------------------------------------
// 3. Anisotropy: brushed metal, with the grain rotated row by row.
void Anisotropy()
{
  vtkNew<vtkRenderer> ren;
  auto cubemap = MakeCubemap();
  ren->SetEnvironmentTexture(cubemap, true);
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOff();

  vtkNew<vtkSkybox> skybox;
  skybox->SetTexture(MakeCubemap(false));
  ren->AddActor(skybox);

  auto mapper = SphereMapper(true);
  const int cols = 5;
  const int rows = 3;
  for (int row = 0; row < rows; ++row)
  {
    for (int col = 0; col < cols; ++col)
    {
      vtkNew<vtkActor> actor;
      actor->SetMapper(mapper);
      actor->SetPosition(col, rows - 1 - row, 0.0);
      actor->SetOrientation(-90.0, 0.0, 0.0);
      auto* p = actor->GetProperty();
      p->SetInterpolationToPBR();
      p->SetColor(0.913, 0.922, 0.924);
      p->SetMetallic(1.0);
      p->SetRoughness(0.28);
      p->SetAnisotropy(col / static_cast<double>(cols - 1));
      p->SetAnisotropyRotation(row * 0.125);
      ren->AddActor(actor);
    }
  }

  auto win = MakeWindow(ren, 1920, 1220);
  auto* cam = ren->GetActiveCamera();
  cam->SetPosition(2.0, 1.0, 6.4);
  cam->SetFocalPoint(2.0, 1.0, 0.0);
  cam->SetViewUp(0.0, 1.0, 0.0);
  cam->SetViewAngle(29.0);
  Save(win, "pbr-anisotropy.png");
}

//------------------------------------------------------------------------------
// 4. The full texture set: base color, occlusion/roughness/metallic, normal and anisotropy.
void TexturedMaterial()
{
  vtkNew<vtkRenderer> ren;
  ren->AutomaticLightCreationOff();
  vtkNew<vtkLight> light;
  light->SetPosition(2.0, 1.6, 2.4);
  light->SetFocalPoint(0.0, 0.0, 0.0);
  light->SetIntensity(1.8);
  ren->AddLight(light);

  auto hdr = MakeHDR();
  ren->SetEnvironmentTexture(hdr);
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();

  vtkNew<vtkSkybox> skybox;
  skybox->SetProjection(vtkSkybox::Sphere);
  skybox->SetFloorRight(0.0, 0.0, 1.0);
  skybox->SetTexture(hdr);
  ren->AddActor(skybox);

  vtkNew<vtkCubeSource> cube;
  vtkNew<vtkTriangleFilter> tri;
  tri->SetInputConnection(cube->GetOutputPort());
  vtkNew<vtkPolyDataTangents> tan;
  tan->SetInputConnection(tri->GetOutputPort());
  vtkNew<vtkPolyDataMapper> mapper;
  mapper->SetInputConnection(tan->GetOutputPort());

  vtkNew<vtkActor> actor;
  actor->SetMapper(mapper);
  actor->SetOrientation(0.0, 35.0, 0.0);
  auto* p = actor->GetProperty();
  p->SetInterpolationToPBR();
  // These act as multipliers over the texture values, so they stay at 1.
  p->SetMetallic(1.0);
  p->SetRoughness(1.0);
  p->SetAnisotropy(1.0);
  p->SetAnisotropyRotation(1.0);
  p->SetBaseColorTexture(LoadPNG("Data/vtk_Base_Color.png", true));
  p->SetORMTexture(LoadPNG("Data/vtk_Material.png", false));
  p->SetNormalTexture(LoadPNG("Data/vtk_Normal.png", false));
  p->SetAnisotropyTexture(LoadPNG("Data/vtk_Anisotropy.png", false));
  ren->AddActor(actor);

  auto win = MakeWindow(ren, 1600, 1600);
  auto* cam = ren->GetActiveCamera();
  cam->SetPosition(1.25, 0.85, 1.85);
  cam->SetFocalPoint(0.0, 0.0, 0.0);
  cam->SetViewUp(0.0, 1.0, 0.0);
  cam->SetViewAngle(36.0);
  Save(win, "pbr-textured-material.png");
}

//------------------------------------------------------------------------------
// 5. Hero shot: the Stanford dragon in polished gold under a captured sky.
void Dragon()
{
  vtkNew<vtkRenderer> ren;
  auto hdr = MakeHDR();
  ren->SetEnvironmentTexture(hdr);
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();

  vtkNew<vtkSkybox> skybox;
  skybox->SetProjection(vtkSkybox::Sphere);
  skybox->SetFloorRight(0.0, 0.0, 1.0);
  skybox->SetTexture(hdr);
  ren->AddActor(skybox);

  vtkNew<vtkPLYReader> reader;
  reader->SetFileName(D("Data/dragon.ply").c_str());
  vtkNew<vtkPolyDataNormals> normals;
  normals->SetInputConnection(reader->GetOutputPort());
  normals->ComputePointNormalsOn();
  normals->SplittingOff();
  vtkNew<vtkPolyDataMapper> mapper;
  mapper->SetInputConnection(normals->GetOutputPort());

  vtkNew<vtkActor> actor;
  actor->SetMapper(mapper);
  auto* p = actor->GetProperty();
  p->SetInterpolationToPBR();
  p->SetColor(1.000, 0.766, 0.336);
  p->SetMetallic(1.0);
  p->SetRoughness(0.18);
  ren->AddActor(actor);

  auto win = MakeWindow(ren, 1920, 1200);
  ren->ResetCamera();
  auto* cam = ren->GetActiveCamera();
  cam->Azimuth(28.0);
  cam->Elevation(4.0);
  cam->OrthogonalizeViewUp();
  cam->Zoom(1.3);
  Save(win, "pbr-dragon-gold.png");
}

//------------------------------------------------------------------------------
// 6. HDR environment: a roughness sweep lit by a high dynamic range capture.
void HdrEnvironment()
{
  vtkNew<vtkRenderer> ren;
  auto hdr = MakeHDR(0.75);
  ren->SetEnvironmentTexture(hdr);
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();

  vtkNew<vtkSkybox> skybox;
  skybox->SetProjection(vtkSkybox::Sphere);
  skybox->SetFloorRight(0.0, 0.0, 1.0);
  skybox->SetTexture(hdr);
  ren->AddActor(skybox);

  auto mapper = SphereMapper(false);
  for (int i = 0; i < 6; ++i)
  {
    vtkNew<vtkActor> actor;
    actor->SetMapper(mapper);
    actor->SetScale(0.46);
    actor->SetPosition(i, 0.0, 0.0);
    auto* p = actor->GetProperty();
    p->SetInterpolationToPBR();
    p->SetColor(0.913, 0.922, 0.924);
    p->SetMetallic(1.0);
    p->SetRoughness(0.03 + i * 0.185);
    ren->AddActor(actor);
  }

  auto win = MakeWindow(ren, 1920, 820);
  auto* cam = ren->GetActiveCamera();
  cam->SetPosition(1.5, 0.20, 9.0);
  cam->SetFocalPoint(1.5, 0.0, 0.0);
  cam->SetViewUp(0.0, 1.0, 0.0);
  cam->SetViewAngle(11.0);
  Save(win, "pbr-hdr-environment.png");
}
}

int main(int argc, char* argv[])
{
  OutDir = argc > 1 ? argv[1] : ".";
  vtkObjectFactory::SetPreferences("RenderingBackend=WebGPU");

  const std::string only = argc > 2 ? argv[2] : "";
  if (only.empty() || only == "grid")    { MaterialGrid(); }
  if (only.empty() || only == "coat")    { ClearCoat(); }
  if (only.empty() || only == "aniso")   { Anisotropy(); }
  if (only.empty() || only == "texture") { TexturedMaterial(); }
  if (only.empty() || only == "dragon")  { Dragon(); }
  if (only.empty() || only == "hdr")     { HdrEnvironment(); }
  return 0;
}
