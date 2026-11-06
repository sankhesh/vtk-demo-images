#pragma once

#include "vtkActor.h"
#include "vtkCamera.h"
#include "vtkColorTransferFunction.h"
#include "vtkImageData.h"
#include "vtkLookupTable.h"
#include "vtkMath.h"
#include "vtkNew.h"
#include "vtkPNGWriter.h"
#include "vtkPolyData.h"
#include "vtkPolyDataMapper.h"
#include "vtkProperty.h"
#include "vtkRenderWindow.h"
#include "vtkRenderer.h"
#include "vtkSmartPointer.h"
#include "vtkTexture.h"
#include "vtkTriangleFilter.h"
#include "vtkTubeFilter.h"
#include "vtkWindowToImageFilter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <iostream>
#include <string>
#include <vector>

namespace bf
{
inline std::string DataRoot = ".";
inline std::string OutDir = ".";
inline int Width = 2560;
inline int Height = 1440;

inline std::string Data(const std::string& rel)
{
  return DataRoot + "/" + rel;
}

struct Stop
{
  double x;
  double r;
  double g;
  double b;
};

inline vtkSmartPointer<vtkLookupTable> Ramp(
  std::initializer_list<Stop> stops, double lo, double hi, int n = 512)
{
  vtkNew<vtkColorTransferFunction> ctf;
  ctf->SetColorSpaceToLab();
  for (const auto& s : stops)
  {
    ctf->AddRGBPoint(s.x, s.r, s.g, s.b);
  }
  auto lut = vtkSmartPointer<vtkLookupTable>::New();
  lut->SetNumberOfTableValues(n);
  lut->SetTableRange(lo, hi);
  for (int i = 0; i < n; ++i)
  {
    double rgb[3];
    ctf->GetColor(static_cast<double>(i) / (n - 1), rgb);
    lut->SetTableValue(i, rgb[0], rgb[1], rgb[2], 1.0);
  }
  lut->Build();
  return lut;
}

inline vtkSmartPointer<vtkLookupTable> VelocityRamp(double lo, double hi)
{
  return Ramp({ { 0.00, 0.10, 0.22, 0.95 }, { 0.35, 0.36, 0.25, 0.95 }, { 0.65, 0.72, 0.22, 0.78 },
                { 1.00, 1.00, 0.12, 0.22 } },
    lo, hi);
}

inline vtkSmartPointer<vtkLookupTable> PressureRamp(double lo, double hi)
{
  return Ramp(
    { { 0.0, 1.0, 1.0, 1.0 }, { 0.5, 1.0, 0.55, 0.66 }, { 1.0, 0.92, 0.05, 0.12 } }, lo, hi);
}

inline vtkSmartPointer<vtkLookupTable> HeatRamp(double lo, double hi)
{
  return Ramp({ { 0.00, 0.30, 0.02, 0.02 }, { 0.30, 0.72, 0.08, 0.03 }, { 0.62, 0.98, 0.45, 0.05 },
                { 0.86, 1.00, 0.82, 0.18 }, { 1.00, 1.00, 0.97, 0.70 } },
    lo, hi);
}

inline vtkSmartPointer<vtkLookupTable> WallRamp(double lo, double hi)
{
  return Ramp({ { 0.00, 0.05, 0.10, 0.35 }, { 0.25, 0.10, 0.45, 0.75 }, { 0.50, 0.55, 0.80, 0.80 },
                { 0.75, 0.98, 0.72, 0.30 }, { 1.00, 0.85, 0.15, 0.10 } },
    lo, hi);
}

inline vtkSmartPointer<vtkTexture> MakeStudio(double exposure = 1.0)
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
    const double elevation = vtkMath::Pi() * ((j + 0.5) / h - 0.5);
    const double y = std::sin(elevation);
    const double r = std::cos(elevation);
    for (int i = 0; i < w; ++i)
    {
      const double azimuth = 2.0 * vtkMath::Pi() * ((i + 0.5) / w - 0.5);
      const double d[3] = { r * std::cos(azimuth), y, r * std::sin(azimuth) };
      const double ambient = 0.030 + 0.045 * std::max(0.0, y);
      double rgb[3] = { ambient * 0.90, ambient * 0.94, ambient };
      for (const auto& lobe : lobes)
      {
        double n[3] = { lobe.dir[0], lobe.dir[1], lobe.dir[2] };
        vtkMath::Normalize(n);
        const double falloff = std::pow(std::max(0.0, vtkMath::Dot(d, n)), lobe.tight) * lobe.gain;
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

  auto texture = vtkSmartPointer<vtkTexture>::New();
  texture->SetColorModeToDirectScalars();
  texture->MipmapOn();
  texture->InterpolateOn();
  texture->SetInputData(image);
  return texture;
}

inline void StudioLighting(vtkRenderer* ren, double exposure = 1.0)
{
  ren->SetEnvironmentTexture(MakeStudio(exposure));
  ren->UseImageBasedLightingOn();
  ren->UseSphericalHarmonicsOn();
}

inline void DarkBackground(vtkRenderer* ren)
{
  ren->GradientBackgroundOn();
  ren->SetBackground(0.015, 0.018, 0.026);
  ren->SetBackground2(0.11, 0.125, 0.155);
}

inline void PaperBackground(vtkRenderer* ren)
{
  ren->GradientBackgroundOn();
  ren->SetBackground(0.62, 0.74, 0.86);
  ren->SetBackground2(0.97, 0.98, 1.0);
}

inline vtkSmartPointer<vtkRenderWindow> MakeWindow(vtkRenderer* ren)
{
  auto win = vtkSmartPointer<vtkRenderWindow>::New();
  win->SetSize(Width, Height);
  win->SetMultiSamples(8);
  win->ShowWindowOff();
  win->UseOffScreenBuffersOn();
  win->AddRenderer(ren);
  return win;
}

inline void Save(vtkRenderWindow* win, const std::string& name)
{
  win->Render();
  vtkNew<vtkWindowToImageFilter> w2i;
  w2i->SetInput(win);
  w2i->ReadFrontBufferOff();
  w2i->Update();
  const std::string path = OutDir + "/" + name;
  vtkNew<vtkPNGWriter> writer;
  writer->SetFileName(path.c_str());
  writer->SetInputConnection(w2i->GetOutputPort());
  writer->Write();
  std::cout << "wrote " << path << std::endl;
}

inline vtkSmartPointer<vtkActor> MakeActor(vtkPolyData* data, vtkLookupTable* lut = nullptr,
  const char* array = nullptr, bool pointData = true)
{
  vtkNew<vtkPolyDataMapper> mapper;
  mapper->SetInputData(data);
  if (lut && array)
  {
    mapper->SetLookupTable(lut);
    mapper->UseLookupTableScalarRangeOn();
    mapper->SetScalarModeToUsePointFieldData();
    if (!pointData)
    {
      mapper->SetScalarModeToUseCellFieldData();
    }
    mapper->SelectColorArray(array);
    mapper->ScalarVisibilityOn();
    mapper->InterpolateScalarsBeforeMappingOn();
  }
  else
  {
    mapper->ScalarVisibilityOff();
  }
  auto actor = vtkSmartPointer<vtkActor>::New();
  actor->SetMapper(mapper);
  return actor;
}

inline void Pbr(vtkActor* actor, double r, double g, double b, double roughness, double metallic = 0.0)
{
  auto* p = actor->GetProperty();
  p->SetInterpolationToPBR();
  p->SetColor(r, g, b);
  p->SetRoughness(roughness);
  p->SetMetallic(metallic);
}

inline vtkSmartPointer<vtkPolyData> Tubes(vtkPolyData* lines, double radius, int sides = 10)
{
  vtkNew<vtkTubeFilter> tubes;
  tubes->SetInputData(lines);
  tubes->SetRadius(radius);
  tubes->SetNumberOfSides(sides);
  tubes->CappingOn();
  vtkNew<vtkTriangleFilter> triangles;
  triangles->SetInputConnection(tubes->GetOutputPort());
  triangles->Update();
  vtkSmartPointer<vtkPolyData> out = triangles->GetOutput();
  return out;
}

inline void AddIllustrativeLines(vtkRenderer* ren, vtkPolyData* lines, vtkLookupTable* lut, double radius)
{
  auto core = MakeActor(Tubes(lines, radius, 12), lut, "speed");
  core->GetProperty()->SetInterpolationToPBR();
  core->GetProperty()->SetRoughness(0.38);
  core->GetProperty()->SetCoatStrength(0.4);
  core->GetProperty()->SetCoatRoughness(0.12);
  ren->AddActor(core);

  auto outline = MakeActor(Tubes(lines, radius * 1.55, 12));
  outline->GetProperty()->SetColor(0.02, 0.02, 0.04);
  outline->GetProperty()->SetAmbient(1.0);
  outline->GetProperty()->SetDiffuse(0.0);
  outline->GetProperty()->SetSpecular(0.0);
  outline->GetProperty()->FrontfaceCullingOn();
  ren->AddActor(outline);
}

inline void Look(vtkRenderer* ren, const double focal[3], const double dir[3], const double up[3],
  double distance, double viewAngle = 30.0)
{
  auto* cam = ren->GetActiveCamera();
  double d[3] = { dir[0], dir[1], dir[2] };
  vtkMath::Normalize(d);
  cam->SetFocalPoint(focal[0], focal[1], focal[2]);
  cam->SetPosition(
    focal[0] - distance * d[0], focal[1] - distance * d[1], focal[2] - distance * d[2]);
  cam->SetViewUp(up[0], up[1], up[2]);
  cam->OrthogonalizeViewUp();
  cam->SetViewAngle(viewAngle);
  ren->ResetCameraClippingRange();
}
}
