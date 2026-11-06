// Renders medical datasets with VTK's WebGPU backend and its PBR materials.
#include "vtkActor.h"
#include "vtkCamera.h"
#include "vtkFlyingEdges3D.h"
#include "vtkHDRReader.h"
#include "vtkImageData.h"
#include "vtkImageGaussianSmooth.h"
#include "vtkImageResize.h"
#include "vtkImageShiftScale.h"
#include "vtkJPEGReader.h"
#include "vtkLight.h"
#include "vtkMath.h"
#include "vtkMetaImageReader.h"
#include "vtkNIFTIImageReader.h"
#include "vtkNew.h"
#include "vtkNrrdReader.h"
#include "vtkObjectFactory.h"
#include "vtkPNGWriter.h"
#include "vtkDataArray.h"
#include "vtkPointData.h"
#include "vtkPolyData.h"
#include "vtkPolyDataConnectivityFilter.h"
#include "vtkPolyDataMapper.h"
#include "vtkPolyDataNormals.h"
#include "vtkProperty.h"
#include "vtkRenderWindow.h"
#include "vtkRenderer.h"
#include "vtkSkybox.h"
#include "vtkSmartPointer.h"
#include "vtkTexture.h"
#include "vtkVolume16Reader.h"
#include "vtkWindowToImageFilter.h"
#include "vtkWindowedSincPolyDataFilter.h"
#include "vtkXMLImageDataReader.h"
#include "vtkCleanPolyData.h"
#include "vtkClipClosedSurface.h"
#include "vtkClipPolyData.h"
#include "vtkPlane.h"
#include "vtkPlaneCollection.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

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

//------------------------------------------------------------------------------
// Environments.

// A dark studio: a broad key light high and to the left, a cool fill on the right, a warm
// rim behind, over a near black room that falls off towards the floor. Equirectangular, in
// VTK's convention: u wraps atan2(z, x) and v runs from straight down to straight up.
vtkSmartPointer<vtkTexture> MakeStudio(double exposure = 1.0, bool flipV = false)
{
  const int w = 1024;
  const int h = 512;
  vtkNew<vtkImageData> image;
  image->SetDimensions(w, h, 1);
  image->AllocateScalars(VTK_FLOAT, 3);

  struct Lobe
  {
    double dir[3];
    double rgb[3];
    double gain;
    double tight;
  };
  const Lobe lobes[3] = {
    { { -0.55, 0.75, 0.45 }, { 1.00, 0.98, 0.94 }, 11.0, 42.0 },
    { { 0.85, 0.08, 0.50 }, { 0.80, 0.86, 1.00 }, 3.4, 14.0 },
    { { 0.10, 0.22, -0.97 }, { 1.00, 0.82, 0.62 }, 4.5, 26.0 },
  };

  float* pixel = static_cast<float*>(image->GetScalarPointer());
  for (int j = 0; j < h; ++j)
  {
    const double v = (j + 0.5) / h;
    const double elevation = vtkMath::Pi() * ((flipV ? 1.0 - v : v) - 0.5);
    const double y = std::sin(elevation);
    const double r = std::cos(elevation);
    for (int i = 0; i < w; ++i)
    {
      const double azimuth = 2.0 * vtkMath::Pi() * ((i + 0.5) / w - 0.5);
      const double d[3] = { r * std::cos(azimuth), y, r * std::sin(azimuth) };

      // the room itself: a little light off the ceiling, almost none off the floor
      const double ambient = 0.030 + 0.045 * std::max(0.0, y);
      double rgb[3] = { ambient * 0.90, ambient * 0.94, ambient };

      for (const auto& lobe : lobes)
      {
        double n[3] = { lobe.dir[0], lobe.dir[1], lobe.dir[2] };
        vtkMath::Normalize(n);
        const double cosine = std::max(0.0, vtkMath::Dot(d, n));
        const double falloff = std::pow(cosine, lobe.tight) * lobe.gain;
        for (int k = 0; k < 3; ++k)
        {
          rgb[k] += falloff * lobe.rgb[k];
        }
      }
      for (int k = 0; k < 3; ++k)
      {
        *pixel++ = static_cast<float>(rgb[k] * exposure);
      }
    }
  }

  vtkNew<vtkTexture> texture;
  texture->SetColorModeToDirectScalars();
  texture->MipmapOn();
  texture->InterpolateOn();
  texture->SetInputData(image);
  return texture;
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
    cubemap->SetInputConnection(i, jpg->GetOutputPort());
  }
  return cubemap;
}

//------------------------------------------------------------------------------
// Datasets.

vtkSmartPointer<vtkImageData> ReadCTHead()
{
  vtkNew<vtkVolume16Reader> reader;
  reader->SetDataDimensions(64, 64);
  reader->SetFilePrefix(D("Data/headsq/quarter").c_str());
  reader->SetImageRange(1, 93);
  reader->SetDataSpacing(3.2, 3.2, 1.5);
  reader->SetDataByteOrderToLittleEndian();
  reader->Update();
  // the slices are coarse and anisotropic: resample to isotropic millimetres so the
  // isosurface has enough triangles to carry a specular highlight
  vtkNew<vtkImageResize> resize;
  resize->SetInputConnection(reader->GetOutputPort());
  resize->SetResizeMethodToOutputSpacing();
  resize->SetOutputSpacing(1.1, 1.1, 1.1);
  resize->InterpolateOn();
  resize->Update();
  vtkSmartPointer<vtkImageData> out = resize->GetOutput();
  return out;
}

vtkSmartPointer<vtkImageData> ReadTooth()
{
  vtkNew<vtkNrrdReader> reader;
  reader->SetFileName(D("Data/tooth.nhdr").c_str());
  reader->Update();
  vtkSmartPointer<vtkImageData> out = reader->GetOutput();
  return out;
}

vtkSmartPointer<vtkImageData> ReadBrainMR()
{
  // the large block of the three block MR head; a real acquisition rather than a template
  vtkNew<vtkXMLImageDataReader> reader;
  reader->SetFileName(D("Data/headmr3blocks/headmr3blocks/headmr3blocks_1_0.vti").c_str());
  reader->Update();
  vtkNew<vtkImageResize> resize;
  resize->SetInputConnection(reader->GetOutputPort());
  resize->SetResizeMethodToOutputSpacing();
  resize->SetOutputSpacing(1.0, 1.0, 1.0);
  resize->InterpolateOn();
  resize->Update();
  vtkSmartPointer<vtkImageData> out = resize->GetOutput();
  return out;
}

void Probe(const char* name, vtkImageData* image)
{
  int dims[3];
  double spacing[3];
  double range[2];
  image->GetDimensions(dims);
  image->GetSpacing(spacing);
  image->GetScalarRange(range);
  double bounds[6];
  image->GetBounds(bounds);
  std::cout << name << ": dims " << dims[0] << "x" << dims[1] << "x" << dims[2] << "  spacing "
            << spacing[0] << "," << spacing[1] << "," << spacing[2] << "  range [" << range[0]
            << ", " << range[1] << "]\n  bounds " << bounds[0] << ".." << bounds[1] << "  "
            << bounds[2] << ".." << bounds[3] << "  " << bounds[4] << ".." << bounds[5] << "\n";

  // deciles of the voxel values, to pick isovalues from rather than guess
  const vtkIdType count = image->GetNumberOfPoints();
  std::vector<double> values;
  values.reserve(count);
  for (vtkIdType i = 0; i < count; ++i)
  {
    values.push_back(image->GetPointData()->GetScalars()->GetTuple1(i));
  }
  std::sort(values.begin(), values.end());
  std::cout << "  deciles";
  for (int d = 1; d < 20; ++d)
  {
    std::cout << " " << static_cast<int>(100.0 * d / 20.0) << "%="
              << values[static_cast<size_t>(count * d / 20)];
  }
  std::cout << "\n";
}

//------------------------------------------------------------------------------
// Surface extraction: contour, keep the body of interest, relax it, and recompute
// smooth normals so the PBR lobes have something continuous to work with.
vtkSmartPointer<vtkPolyData> Isosurface(
  vtkImageData* image, double value, double smoothingSigma = 0.0, bool largestRegion = true)
{
  vtkSmartPointer<vtkAlgorithm> source;
  vtkNew<vtkFlyingEdges3D> contour;
  if (smoothingSigma > 0.0)
  {
    vtkNew<vtkImageGaussianSmooth> blur;
    blur->SetInputData(image);
    blur->SetDimensionality(3);
    blur->SetStandardDeviation(smoothingSigma, smoothingSigma, smoothingSigma);
    contour->SetInputConnection(blur->GetOutputPort());
  }
  else
  {
    contour->SetInputData(image);
  }
  contour->SetValue(0, value);
  contour->ComputeNormalsOff();
  contour->ComputeGradientsOff();
  contour->ComputeScalarsOff();

  vtkNew<vtkPolyDataConnectivityFilter> largest;
  vtkNew<vtkWindowedSincPolyDataFilter> relax;
  if (largestRegion)
  {
    largest->SetInputConnection(contour->GetOutputPort());
    largest->SetExtractionModeToLargestRegion();
    relax->SetInputConnection(largest->GetOutputPort());
  }
  else
  {
    relax->SetInputConnection(contour->GetOutputPort());
  }
  relax->SetNumberOfIterations(30);
  relax->SetPassBand(0.025);
  relax->FeatureEdgeSmoothingOff();
  relax->BoundarySmoothingOn();
  relax->NonManifoldSmoothingOn();
  relax->NormalizeCoordinatesOn();

  vtkNew<vtkPolyDataNormals> normals;
  normals->SetInputConnection(relax->GetOutputPort());
  normals->SetFeatureAngle(90.0);
  normals->SplittingOff();
  normals->ConsistencyOn();
  normals->AutoOrientNormalsOn();
  normals->Update();

  vtkSmartPointer<vtkPolyData> out = normals->GetOutput();
  double ob[6];
  out->GetBounds(ob);
  std::cout << "  iso " << value << ": " << out->GetNumberOfPoints() << " points, "
            << out->GetNumberOfCells() << " cells, bounds " << ob[1] - ob[0] << " x "
            << ob[3] - ob[2] << " x " << ob[5] - ob[4] << "\n";
  return out;
}

// The head scan stops part way up the cranium. Framing on the part of the surface below
// the cut keeps the open rim out of the picture. Orient first and fit afterwards, or the
// rotation walks the subject off centre.
void Frame(vtkRenderer* ren, vtkPolyData* surface, double keepFromTop, double azimuth,
  double elevation, double zoom)
{
  double b[6];
  surface->GetBounds(b);
  b[4] += keepFromTop * (b[5] - b[4]);
  ren->ResetCamera(b);
  auto* cam = ren->GetActiveCamera();
  cam->Azimuth(azimuth);
  cam->Elevation(elevation);
  cam->OrthogonalizeViewUp();
  ren->ResetCamera(b);
  cam->Zoom(zoom);
  ren->ResetCameraClippingRange();
}

//------------------------------------------------------------------------------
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

// A dark, slightly cool backdrop for the shots that have no skybox.
void DarkBackground(vtkRenderer* ren)
{
  ren->GradientBackgroundOn();
  ren->SetBackground(0.02, 0.024, 0.032);
  ren->SetBackground2(0.13, 0.145, 0.175);
}

//------------------------------------------------------------------------------
// 1. The CT skull as a polished ivory cast, lit only by the studio environment.
void SkullIvory(bool flipV)
{
  std::cout << "skull ivory\n";
  auto head = ReadCTHead();
  Probe("  ct head", head);
  auto bone = Isosurface(head, 1150.0, 2.0);

  vtkNew<vtkRenderer> ren;
  DarkBackground(ren);
  ren->SetEnvironmentTexture(MakeStudio(1.0, flipV));
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();
  ren->AutomaticLightCreationOff();

  vtkNew<vtkPolyDataMapper> mapper;
  mapper->SetInputData(bone);
  vtkNew<vtkActor> actor;
  actor->SetMapper(mapper);
  auto* p = actor->GetProperty();
  p->SetInterpolationToPBR();
  p->SetColor(0.93, 0.90, 0.83);
  p->SetMetallic(0.0);
  p->SetRoughness(0.26);
  ren->AddActor(actor);

  auto win = MakeWindow(ren, 1400, 1500);
  auto* cam = ren->GetActiveCamera();
  cam->SetViewUp(0.0, 0.0, -1.0);
  cam->SetPosition(0.0, 1.0, 0.0);
  cam->SetFocalPoint(0.0, 0.0, 0.0);
  Frame(ren, bone, 0.0, 35.0, 10.0, 1.85);
  Save(win, "medical-ct-skull-ivory.png");
}

//------------------------------------------------------------------------------
// 2. The same skull cast in bronze, in a captured high dynamic range environment.
void SkullBronze()
{
  std::cout << "skull bronze\n";
  auto head = ReadCTHead();
  auto bone = Isosurface(head, 1150.0, 2.0);

  vtkNew<vtkRenderer> ren;
  auto hdr = MakeHDR(0.85);
  ren->SetEnvironmentTexture(hdr);
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();
  ren->AutomaticLightCreationOff();

  // no skybox: the captured environment is only 1k across and smears when it fills the
  // frame, but it still lights and reflects in the metal
  DarkBackground(ren);

  vtkNew<vtkPolyDataMapper> mapper;
  mapper->SetInputData(bone);
  vtkNew<vtkActor> actor;
  actor->SetMapper(mapper);
  auto* p = actor->GetProperty();
  p->SetInterpolationToPBR();
  p->SetColor(0.72, 0.45, 0.20);
  p->SetMetallic(1.0);
  p->SetRoughness(0.30);
  ren->AddActor(actor);

  auto win = MakeWindow(ren, 1400, 1500);
  auto* cam = ren->GetActiveCamera();
  cam->SetViewUp(0.0, 0.0, -1.0);
  cam->SetPosition(0.0, 1.0, 0.0);
  cam->SetFocalPoint(0.0, 0.0, 0.0);
  Frame(ren, bone, 0.0, -40.0, 12.0, 1.70);
  Save(win, "medical-ct-skull-bronze.png");
}

//------------------------------------------------------------------------------
// 3. One anatomy, six materials: the roughness axis read on a real surface rather
// than on a sphere.
void SkullMaterials(bool flipV)
{
  std::cout << "skull material sweep\n";
  auto head = ReadCTHead();
  auto bone = Isosurface(head, 1150.0, 2.0);
  double b[6];
  bone->GetBounds(b);
  const double keep = 0.0;
  const double zlo = b[4] + keep * (b[5] - b[4]);
  const double pitchX = 1.06 * (b[1] - b[0]);
  const double pitchZ = 1.10 * (b[5] - zlo);
  const double center[3] = { 0.5 * (b[0] + b[1]), 0.5 * (b[2] + b[3]), 0.5 * (zlo + b[5]) };

  vtkNew<vtkRenderer> ren;
  DarkBackground(ren);
  ren->SetEnvironmentTexture(MakeStudio(1.0, flipV));
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();
  ren->AutomaticLightCreationOff();

  vtkNew<vtkPolyDataMapper> mapper;
  mapper->SetInputData(bone);
  const int cols = 3;
  const int rows = 2;
  for (int row = 0; row < rows; ++row)
  {
    for (int col = 0; col < cols; ++col)
    {
      vtkNew<vtkActor> actor;
      actor->SetMapper(mapper);
      // view up is -z, so the first row has to sit at the smaller z
      actor->SetPosition((col - 0.5 * (cols - 1)) * pitchX, 0.0, (row - 0.5) * pitchZ);
      auto* p = actor->GetProperty();
      p->SetInterpolationToPBR();
      if (row == 0)
      {
        // steel, from polished to matte
        p->SetMetallic(1.0);
        p->SetColor(0.84, 0.86, 0.88);
        p->SetRoughness(0.06 + col * 0.34);
      }
      else
      {
        // bone under a varnish of growing strength: the base has to darken as the coat
        // takes a larger share of the light
        p->SetMetallic(0.0);
        p->SetColor(0.93, 0.90, 0.83);
        p->SetRoughness(0.45);
        p->SetCoatStrength(col * 0.5);
        p->SetCoatIOR(1.8);
        p->SetCoatRoughness(0.06);
      }
      ren->AddActor(actor);
    }
  }

  const double halfWidth = 0.5 * cols * pitchX;
  const double halfHeight = 0.5 * rows * pitchZ;
  const int width = 1800;
  const int height = static_cast<int>(width * halfHeight / halfWidth);
  auto win = MakeWindow(ren, width, height);
  auto* cam = ren->GetActiveCamera();
  cam->ParallelProjectionOn();
  cam->SetViewUp(0.0, 0.0, -1.0);
  cam->SetPosition(center[0], center[1] + 800.0, center[2]);
  cam->SetFocalPoint(center[0], center[1], center[2]);
  cam->SetParallelScale(1.04 * halfHeight);
  ren->ResetCameraClippingRange();
  Save(win, "medical-ct-skull-materials.png");
}

//------------------------------------------------------------------------------
// 4. A tooth: dentine under enamel, the enamel carrying a clear coat. This is the
// layering the clear coat is for, and it is what the base layer attenuation fix changes.
void ToothEnamel(bool flipV, double enamelIso, double bodyIso)
{
  (void)enamelIso;
  std::cout << "tooth enamel\n";
  auto tooth = ReadTooth();
  auto body = Isosurface(tooth, bodyIso, 1.6);

  vtkNew<vtkRenderer> ren;
  DarkBackground(ren);
  ren->SetEnvironmentTexture(MakeStudio(1.0, flipV));
  ren->SetEnvironmentUp(0.0, 0.0, 1.0);
  ren->SetEnvironmentRight(1.0, 0.0, 0.0);
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();
  ren->AutomaticLightCreationOff();

  vtkNew<vtkPolyDataMapper> mapper;
  mapper->SetInputData(body);
  vtkNew<vtkActor> actor;
  actor->SetMapper(mapper);
  auto* p = actor->GetProperty();
  p->SetInterpolationToPBR();
  p->SetColor(0.95, 0.93, 0.87);
  p->SetMetallic(0.0);
  p->SetRoughness(0.50);
  // enamel refracts at about 1.63, and it is far smoother than the tooth under it
  p->SetCoatStrength(1.0);
  p->SetCoatIOR(1.63);
  p->SetCoatRoughness(0.05);
  p->SetCoatColor(1.0, 1.0, 1.0);
  ren->AddActor(actor);

  auto win = MakeWindow(ren, 1000, 1450);
  auto* cam = ren->GetActiveCamera();
  cam->SetViewUp(0.0, 0.0, 1.0);
  cam->SetPosition(0.0, -1.0, 0.0);
  cam->SetFocalPoint(0.0, 0.0, 0.0);
  Frame(ren, body, 0.0, 28.0, 10.0, 1.35);
  Save(win, "medical-tooth-enamel.png");
}

//------------------------------------------------------------------------------
// 5. The CT skin surface, as a dielectric with the faint sheen of a coated surface.
void Skin(bool flipV)
{
  std::cout << "ct skin\n";
  auto head = ReadCTHead();
  auto skin = Isosurface(head, 500.0, 2.0);

  vtkNew<vtkRenderer> ren;
  DarkBackground(ren);
  ren->SetEnvironmentTexture(MakeStudio(1.25, flipV));
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();
  ren->AutomaticLightCreationOff();

  vtkNew<vtkPolyDataMapper> mapper;
  mapper->SetInputData(skin);
  vtkNew<vtkActor> actor;
  actor->SetMapper(mapper);
  auto* p = actor->GetProperty();
  p->SetInterpolationToPBR();
  p->SetColor(0.82, 0.57, 0.47);
  p->SetMetallic(0.0);
  p->SetRoughness(0.50);
  // skin is not bare: a weak, broad coat carries the sheen without making it wet
  p->SetCoatStrength(0.55);
  p->SetCoatIOR(1.4);
  p->SetCoatRoughness(0.25);
  ren->AddActor(actor);

  auto win = MakeWindow(ren, 1400, 1500);
  auto* cam = ren->GetActiveCamera();
  cam->SetViewUp(0.0, 0.0, -1.0);
  cam->SetPosition(0.0, 1.0, 0.0);
  cam->SetFocalPoint(0.0, 0.0, 0.0);
  Frame(ren, skin, 0.0, 35.0, 5.0, 1.55);
  Save(win, "medical-ct-skin.png");
}

//------------------------------------------------------------------------------
// 6. The two CT surfaces together, the skin opened on the near side so the bone shows
// through: a coated dielectric over a matte one, in a single scene.
void Cutaway(bool flipV)
{
  std::cout << "ct cutaway\n";
  auto head = ReadCTHead();
  auto skin = Isosurface(head, 500.0, 2.0);
  auto bone = Isosurface(head, 1150.0, 2.0);

  double b[6];
  skin->GetBounds(b);
  vtkNew<vtkPlane> plane;
  plane->SetOrigin(0.5 * (b[0] + b[1]), 0.5 * (b[2] + b[3]), 0.5 * (b[4] + b[5]));
  plane->SetNormal(1.0, 0.0, 0.0);
  vtkNew<vtkClipPolyData> clip;
  clip->SetInputData(skin);
  clip->SetClipFunction(plane);
  clip->Update();

  vtkNew<vtkRenderer> ren;
  DarkBackground(ren);
  ren->SetEnvironmentTexture(MakeStudio(1.0, flipV));
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();
  ren->AutomaticLightCreationOff();

  vtkNew<vtkLight> key;
  key->SetLightTypeToCameraLight();
  key->SetPosition(-0.6, 0.7, 1.0);
  key->SetFocalPoint(0.0, 0.0, 0.0);
  key->SetColor(1.0, 0.96, 0.92);
  key->SetIntensity(0.45);
  ren->AddLight(key);

  vtkNew<vtkPolyDataMapper> boneMapper;
  boneMapper->SetInputData(bone);
  vtkNew<vtkActor> boneActor;
  boneActor->SetMapper(boneMapper);
  auto* bp = boneActor->GetProperty();
  bp->SetInterpolationToPBR();
  bp->SetColor(0.93, 0.90, 0.83);
  bp->SetMetallic(0.0);
  bp->SetRoughness(0.30);
  ren->AddActor(boneActor);

  vtkNew<vtkPolyDataMapper> skinMapper;
  skinMapper->SetInputConnection(clip->GetOutputPort());
  vtkNew<vtkActor> skinActor;
  skinActor->SetMapper(skinMapper);
  auto* sp = skinActor->GetProperty();
  sp->SetInterpolationToPBR();
  // no coat here: the base dielectric's own lobe at F0 0.04 is all the sheen skin has,
  // and a rough one keeps it from reading as glazed clay
  sp->SetColor(0.76, 0.56, 0.50);
  sp->SetMetallic(0.0);
  sp->SetRoughness(0.62);
  sp->SetCoatStrength(0.0);
  ren->AddActor(skinActor);

  auto win = MakeWindow(ren, 1400, 1500);
  auto* cam = ren->GetActiveCamera();
  cam->SetViewUp(0.0, 0.0, -1.0);
  cam->SetPosition(0.0, 1.0, 0.0);
  cam->SetFocalPoint(0.0, 0.0, 0.0);
  Frame(ren, skin, 0.0, 8.0, 4.0, 1.80);
  Save(win, "medical-ct-cutaway.png");
}

//------------------------------------------------------------------------------
// 7. The tooth twice over: cut and capped on the left, the same cut shown instead by
// making the body translucent on the right. The translucent pane is what the WebGPU
// backend's deep framebuffer is for: the dense enamel sits inside the body surface, so
// blending in draw order would composite the two in whatever order they happened to be
// recorded. The A-buffer sorts the fragments per pixel and the nesting comes out right
// from any angle.
void ToothSplit(bool flipV, double enamelIso, double bodyIso)
{
  std::cout << "tooth split\n";
  auto tooth = ReadTooth();
  auto body = Isosurface(tooth, bodyIso, 1.6);
  auto enamel = Isosurface(tooth, enamelIso, 1.6, false);

  auto environment = MakeStudio(1.0, flipV);

  // Two tissues, two ways round. Which one is made translucent decides what the picture is
  // about, and the deep framebuffer composites either nesting correctly: on the left the
  // viewer looks through the enamel at the dentine under it, on the right through the whole
  // body at the dense crown inside it.
  auto makeRenderer = [&environment](double x0, double x1)
  {
    vtkSmartPointer<vtkRenderer> ren = vtkSmartPointer<vtkRenderer>::New();
    ren->SetViewport(x0, 0.0, x1, 1.0);
    ren->GradientBackgroundOn();
    ren->SetBackground(0.02, 0.024, 0.032);
    ren->SetBackground2(0.13, 0.145, 0.175);
    ren->SetEnvironmentTexture(environment);
    // the specimen stands along +z, so the environment has to be turned to match or its
    // key light falls behind the subject
    ren->SetEnvironmentUp(0.0, 0.0, 1.0);
    ren->SetEnvironmentRight(1.0, 0.0, 0.0);
    ren->UseImageBasedLightingOn();
    ren->UseSphericalHarmonicsOn();
    ren->AutomaticLightCreationOff();
    return ren;
  };

  auto addSurface = [](vtkRenderer* ren, vtkPolyData* surface, const double color[3],
                      double metallic, double roughness, double coat, double opacity)
  {
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(surface);
    vtkNew<vtkActor> actor;
    actor->SetMapper(mapper);
    auto* p = actor->GetProperty();
    p->SetInterpolationToPBR();
    p->SetColor(color[0], color[1], color[2]);
    p->SetMetallic(metallic);
    p->SetRoughness(roughness);
    if (coat > 0.0)
    {
      p->SetCoatStrength(coat);
      p->SetCoatIOR(1.63);
      p->SetCoatRoughness(0.04);
      p->SetCoatColor(1.0, 1.0, 1.0);
    }
    p->SetOpacity(opacity);
    ren->AddActor(actor);
  };

  const double enamelColor[3] = { 0.93, 0.95, 0.96 };
  const double dentineColor[3] = { 0.80, 0.60, 0.37 };
  // measured silver reflectance; titanium, { 0.542, 0.497, 0.449 }, is the more clinical
  // choice but it goes muddy once it is read through a translucent dielectric
  const double silverColor[3] = { 0.972, 0.960, 0.915 };

  // left: the enamel is the glass, and the dentine shows through it
  auto glazed = makeRenderer(0.0, 0.5);
  addSurface(glazed, body, dentineColor, 0.0, 0.58, 0.0, 1.0);
  addSurface(glazed, enamel, enamelColor, 0.0, 0.30, 1.0, 0.45);

  // right: a restoration. The crown is polished metal and the body around it is enamel, so
  // the metal is read through a translucent dielectric rather than against a background
  auto hollow = makeRenderer(0.5, 1.0);
  addSurface(hollow, enamel, silverColor, 1.0, 0.10, 0.0, 1.0);
  addSurface(hollow, body, enamelColor, 0.0, 0.30, 0.8, 0.25);

  auto win = MakeWindow(glazed, 1800, 1250);
  win->AddRenderer(hollow);
  hollow->SetActiveCamera(glazed->GetActiveCamera());

  auto* cam = glazed->GetActiveCamera();
  cam->SetViewUp(0.0, 0.0, 1.0);
  cam->SetPosition(0.0, -1.0, 0.0);
  cam->SetFocalPoint(0.0, 0.0, 0.0);
  Frame(glazed, body, 0.0, 24.0, 10.0, 1.30);
  hollow->ResetCameraClippingRange();
  Save(win, "medical-tooth-split.png");
}

}

int main(int argc, char* argv[])
{
  OutDir = argc > 1 ? argv[1] : ".";
  const std::string only = argc > 2 ? argv[2] : "";
  const bool flipV = argc > 3 && std::string(argv[3]) == "flip";
  // isovalues may be overridden on the command line while framing a shot
  const double isoA = argc > 4 ? std::atof(argv[4]) : 0.0;
  const double isoB = argc > 5 ? std::atof(argv[5]) : 0.0;

  vtkObjectFactory::SetPreferences("RenderingBackend=WebGPU");

  if (only == "probe")
  {
    auto head = ReadCTHead();
    Probe("ct head", head);
    auto tooth = ReadTooth();
    Probe("tooth", tooth);
    auto brain = ReadBrainMR();
    Probe("mr head", brain);
    return 0;
  }

  if (only.empty() || only == "ivory")    { SkullIvory(flipV); }
  if (only.empty() || only == "bronze")   { SkullBronze(); }
  if (only.empty() || only == "sweep")    { SkullMaterials(flipV); }
  if (only.empty() || only == "tooth")
  {
    ToothEnamel(flipV, isoA > 0.0 ? isoA : 1050.0, isoB > 0.0 ? isoB : 550.0);
  }
  if (only.empty() || only == "skin")     { Skin(flipV); }
  if (only.empty() || only == "cutaway") { Cutaway(flipV); }
  if (only.empty() || only == "split")
  {
    ToothSplit(flipV, isoA > 0.0 ? isoA : 1050.0, isoB > 0.0 ? isoB : 550.0);
  }
  return 0;
}
