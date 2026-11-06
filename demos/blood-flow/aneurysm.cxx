#include "Common.h"
#include "FlowField.h"

#include "vtkAppendPolyData.h"
#include "vtkCellArray.h"
#include "vtkCellData.h"
#include "vtkCellDataToPointData.h"
#include "vtkCleanPolyData.h"
#include "vtkClipPolyData.h"
#include "vtkCone.h"
#include "vtkDoubleArray.h"
#include "vtkFlyingEdges3D.h"
#include "vtkFloatArray.h"
#include "vtkGradientFilter.h"
#include "vtkImageData.h"
#include "vtkImageEuclideanDistance.h"
#include "vtkMinimalStandardRandomSequence.h"
#include "vtkObjectFactory.h"
#include "vtkPLYReader.h"
#include "vtkParametricEllipsoid.h"
#include "vtkParametricFunctionSource.h"
#include "vtkParametricTorus.h"
#include "vtkPlaneSource.h"
#include "vtkPointData.h"
#include "vtkPoints.h"
#include "vtkPolyDataConnectivityFilter.h"
#include "vtkPolyDataNormals.h"
#include "vtkSphere.h"
#include "vtkStreamTracer.h"
#include "vtkTransform.h"
#include "vtkTransformFilter.h"
#include "vtkTriangleFilter.h"
#include "vtkTubeFilter.h"
#include "vtkUnsignedCharArray.h"
#include "vtkWindowedSincPolyDataFilter.h"
#include "vtkXMLImageDataReader.h"
#include "vtkXMLUnstructuredGridReader.h"
#include "vtkUnstructuredGrid.h"
#include "vtkDataSetSurfaceFilter.h"

#include <cstdlib>
#include <random>

namespace
{
using namespace bf;

struct Sample
{
  std::string Name;
  int Frame = 1;
  vtkSmartPointer<vtkImageData> Flow;
  vtkSmartPointer<vtkPolyData> Wall;
  Grid G;
  std::vector<float> Velocity;
  std::vector<float> Vof;
  std::vector<float> Vorticity;
  std::vector<float> Pressure;
  double MaxSpeed = 0.0;
  double SpeedHi = 0.0;
  Vec3 SacCenter{};
  double SacRadius = 0.0;
};

std::string Para(const std::string& sample)
{
  return Data("zenodo-15468921/direct/" + sample + "/post/convert_Cartesian/output/para/");
}

vtkSmartPointer<vtkImageData> ReadVti(const std::string& path)
{
  vtkNew<vtkXMLImageDataReader> reader;
  reader->SetFileName(path.c_str());
  reader->Update();
  vtkSmartPointer<vtkImageData> out = reader->GetOutput();
  return out;
}

int PeakFrame(const std::string& sample, const std::vector<float>& vof)
{
  int best = 1;
  double bestMean = -1.0;
  for (int f = 1; f <= 12; ++f)
  {
    auto image = ReadVti(Para(sample) + "uvw_" + std::to_string(f) + ".vti");
    auto* v = image->GetPointData()->GetArray(0);
    double sum = 0.0;
    double count = 0.0;
    for (vtkIdType i = 0; i < v->GetNumberOfTuples(); ++i)
    {
      if (vof[static_cast<size_t>(i)] > 0.5f)
      {
        double t[3];
        v->GetTuple(i, t);
        sum += std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
        count += 1.0;
      }
    }
    const double mean = sum / std::max(1.0, count);
    std::cout << "  frame " << f << " mean speed " << mean << "\n";
    if (mean > bestMean)
    {
      bestMean = mean;
      best = f;
    }
  }
  return best;
}

vtkSmartPointer<vtkPolyData> SmoothNormals(vtkPolyData* input, int iterations = 20)
{
  vtkNew<vtkCleanPolyData> clean;
  clean->SetInputData(input);
  vtkNew<vtkWindowedSincPolyDataFilter> relax;
  relax->SetInputConnection(clean->GetOutputPort());
  relax->SetNumberOfIterations(iterations);
  relax->SetPassBand(0.05);
  relax->BoundarySmoothingOff();
  relax->NonManifoldSmoothingOn();
  relax->NormalizeCoordinatesOn();
  vtkNew<vtkPolyDataNormals> normals;
  normals->SetInputConnection(relax->GetOutputPort());
  normals->SplittingOff();
  normals->ConsistencyOn();
  normals->AutoOrientNormalsOn();
  normals->Update();
  vtkSmartPointer<vtkPolyData> out = normals->GetOutput();
  return out;
}

Sample Load(const std::string& name, int frame)
{
  Sample s;
  s.Name = name;
  std::cout << name << "\n";
  auto chi = ReadVti(Para(name) + "chi_0.vti");
  s.Vof = ToVector(chi->GetPointData()->GetArray(0));
  s.Frame = frame > 0 ? frame : PeakFrame(name, s.Vof);
  std::cout << "  using frame " << s.Frame << "\n";

  auto uvw = ReadVti(Para(name) + "uvw_" + std::to_string(s.Frame) + ".vti");
  auto p = ReadVti(Para(name) + "p_" + std::to_string(s.Frame) + ".vti");

  s.Flow = vtkSmartPointer<vtkImageData>::New();
  s.Flow->CopyStructure(uvw);
  auto* velocity = uvw->GetPointData()->GetArray(0);
  velocity->SetName("velocity");
  auto* pressure = p->GetPointData()->GetArray(0);
  pressure->SetName("pressure");
  auto* vof = chi->GetPointData()->GetArray(0);
  vof->SetName("vof");

  vtkNew<vtkFloatArray> masked;
  masked->SetName("velocity");
  masked->SetNumberOfComponents(3);
  masked->SetNumberOfTuples(velocity->GetNumberOfTuples());
  vtkNew<vtkFloatArray> speed;
  speed->SetName("speed");
  speed->SetNumberOfTuples(velocity->GetNumberOfTuples());
  for (vtkIdType i = 0; i < velocity->GetNumberOfTuples(); ++i)
  {
    double t[3];
    velocity->GetTuple(i, t);
    const double w = std::clamp(2.0 * vof->GetTuple1(i) - 0.5, 0.0, 1.0);
    t[0] *= w;
    t[1] *= w;
    t[2] *= w;
    masked->SetTuple(i, t);
    const double m = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
    speed->SetValue(i, static_cast<float>(m));
    s.MaxSpeed = std::max(s.MaxSpeed, m);
  }
  std::vector<float> speeds;
  for (vtkIdType i = 0; i < speed->GetNumberOfTuples(); ++i)
  {
    if (vof->GetTuple1(i) > 0.9)
    {
      speeds.push_back(speed->GetValue(i));
    }
  }
  std::sort(speeds.begin(), speeds.end());
  s.SpeedHi = speeds[speeds.size() * 98 / 100];
  s.Flow->GetPointData()->AddArray(masked);
  s.Flow->GetPointData()->AddArray(speed);
  s.Flow->GetPointData()->AddArray(pressure);
  s.Flow->GetPointData()->AddArray(vof);
  s.Flow->GetPointData()->SetActiveVectors("velocity");

  vtkNew<vtkGradientFilter> gradient;
  gradient->SetInputData(s.Flow);
  gradient->SetInputArrayToProcess(0, 0, 0, vtkDataObject::FIELD_ASSOCIATION_POINTS, "velocity");
  gradient->ComputeGradientOff();
  gradient->ComputeVorticityOn();
  gradient->SetVorticityArrayName("vorticity");
  gradient->Update();
  auto* vorticity = vtkDataSet::SafeDownCast(gradient->GetOutput())->GetPointData()->GetArray("vorticity");
  s.Flow->GetPointData()->AddArray(vorticity);

  s.G = Grid(s.Flow);
  s.Velocity = ToVector(masked);
  s.Vorticity = ToVector(vorticity);
  s.Pressure = ToVector(pressure);

  double range[2];
  pressure->GetRange(range);
  std::cout << "  max speed " << s.MaxSpeed << " m/s, 98th percentile " << s.SpeedHi << " m/s, pressure " << range[0] << " .. " << range[1]
            << " Pa\n";

  vtkNew<vtkImageData> vofImage;
  vofImage->CopyStructure(s.Flow);
  vofImage->GetPointData()->SetScalars(vof);
  vtkNew<vtkFlyingEdges3D> contour;
  contour->SetInputData(vofImage);
  contour->SetValue(0, 0.5);
  contour->ComputeNormalsOff();
  contour->Update();
  vtkNew<vtkPolyDataConnectivityFilter> largest;
  largest->SetInputConnection(contour->GetOutputPort());
  largest->SetExtractionModeToLargestRegion();
  largest->Update();
  s.Wall = SmoothNormals(largest->GetOutput(), 25);

  vtkNew<vtkImageData> solid;
  solid->CopyStructure(s.Flow);
  solid->AllocateScalars(VTK_FLOAT, 1);
  auto* solidPtr = static_cast<float*>(solid->GetScalarPointer());
  const auto& dims = s.G.Dims;
  for (int k = 0; k < dims[2]; ++k)
  {
    for (int j = 0; j < dims[1]; ++j)
    {
      for (int i = 0; i < dims[0]; ++i)
      {
        const size_t id = static_cast<size_t>((k * dims[1] + j) * dims[0] + i);
        const bool border = i == 0 || j == 0 || k == 0 || i == dims[0] - 1 || j == dims[1] - 1 ||
          k == dims[2] - 1;
        solidPtr[id] = (s.Vof[id] > 0.5f && !border) ? 1e6f : 0.0f;
      }
    }
  }
  vtkNew<vtkImageEuclideanDistance> distance;
  distance->SetInputData(solid);
  distance->InitializeOn();
  distance->ConsiderAnisotropyOn();
  distance->Update();
  auto* d2 = distance->GetOutput()->GetPointData()->GetScalars();
  vtkIdType bestId = 0;
  double best = -1.0;
  for (vtkIdType i = 0; i < d2->GetNumberOfTuples(); ++i)
  {
    if (d2->GetTuple1(i) > best && d2->GetTuple1(i) < 1e5)
    {
      best = d2->GetTuple1(i);
      bestId = i;
    }
  }
  s.Flow->GetPoint(bestId, s.SacCenter.data());
  s.SacRadius = 1e30;
  for (vtkIdType i = 0; i < s.Wall->GetNumberOfPoints(); ++i)
  {
    Vec3 q;
    s.Wall->GetPoint(i, q.data());
    s.SacRadius = std::min(s.SacRadius, Norm(Sub(q, s.SacCenter)));
  }
  double b[6];
  s.Wall->GetBounds(b);
  std::cout << "  wall bounds " << b[0] << ".." << b[1] << "  " << b[2] << ".." << b[3] << "  "
            << b[4] << ".." << b[5] << "\n  sac center " << s.SacCenter[0] << " " << s.SacCenter[1]
            << " " << s.SacCenter[2] << " radius " << s.SacRadius << "\n";
  return s;
}

vtkSmartPointer<vtkPolyData> Streamlines(const Sample& s, int count, unsigned seed)
{
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  vtkNew<vtkPoints> points;
  double b[6];
  s.Flow->GetBounds(b);
  int attempts = 0;
  while (points->GetNumberOfPoints() < count && attempts < count * 400)
  {
    ++attempts;
    const Vec3 p = { b[0] + u(rng) * (b[1] - b[0]), b[2] + u(rng) * (b[3] - b[2]),
      b[4] + u(rng) * (b[5] - b[4]) };
    double vof = 0.0;
    double v[3];
    if (!s.G.Sample<1>(s.Vof, p, &vof) || vof < 0.9)
    {
      continue;
    }
    s.G.Sample<3>(s.Velocity, p, v);
    const double speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (u(rng) > 0.25 + 0.75 * std::min(1.0, speed / (0.5 * s.MaxSpeed)))
    {
      continue;
    }
    points->InsertNextPoint(p.data());
  }
  vtkNew<vtkPolyData> seeds;
  seeds->SetPoints(points);

  vtkNew<vtkStreamTracer> tracer;
  tracer->SetInputData(s.Flow);
  tracer->SetSourceData(seeds);
  tracer->SetInputArrayToProcess(0, 0, 0, vtkDataObject::FIELD_ASSOCIATION_POINTS, "velocity");
  tracer->SetIntegratorTypeToRungeKutta45();
  tracer->SetIntegrationDirectionToBoth();
  tracer->SetIntegrationStepUnit(vtkStreamTracer::CELL_LENGTH_UNIT);
  tracer->SetInitialIntegrationStep(0.2);
  tracer->SetMinimumIntegrationStep(0.05);
  tracer->SetMaximumIntegrationStep(0.5);
  tracer->SetMaximumNumberOfSteps(6000);
  tracer->SetMaximumPropagation(400.0);
  tracer->SetTerminalSpeed(0.004);
  tracer->Update();

  vtkNew<vtkPolyData> lines;
  lines->ShallowCopy(tracer->GetOutput());
  auto* v = lines->GetPointData()->GetArray("velocity");
  vtkNew<vtkFloatArray> speed;
  speed->SetName("speed");
  speed->SetNumberOfTuples(lines->GetNumberOfPoints());
  for (vtkIdType i = 0; i < lines->GetNumberOfPoints(); ++i)
  {
    double t[3];
    v->GetTuple(i, t);
    speed->SetValue(i, static_cast<float>(std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2])));
  }
  lines->GetPointData()->AddArray(speed);

  vtkNew<vtkPolyData> kept;
  vtkNew<vtkCellArray> cells;
  vtkIdType npts;
  const vtkIdType* ids;
  auto* src = lines->GetLines();
  src->InitTraversal();
  while (src->GetNextCell(npts, ids))
  {
    double length = 0.0;
    for (vtkIdType k = 1; k < npts; ++k)
    {
      double a[3];
      double c[3];
      lines->GetPoint(ids[k - 1], a);
      lines->GetPoint(ids[k], c);
      length += std::sqrt(vtkMath::Distance2BetweenPoints(a, c));
    }
    if (length > 4.0)
    {
      cells->InsertNextCell(npts, ids);
    }
  }
  kept->SetPoints(lines->GetPoints());
  kept->SetLines(cells);
  kept->GetPointData()->PassData(lines->GetPointData());
  vtkNew<vtkCleanPolyData> clean;
  clean->SetInputData(kept);
  clean->PointMergingOff();
  clean->Update();
  std::cout << "  " << points->GetNumberOfPoints() << " seeds, " << clean->GetOutput()->GetNumberOfLines()
            << " streamlines\n";
  vtkSmartPointer<vtkPolyData> out = clean->GetOutput();
  return out;
}

struct Lens
{
  Vec3 Eye;
  Vec3 Axis;
  double HalfAngle;
  vtkSmartPointer<vtkCone> Cone;
};

Lens MakeLens(vtkCamera* cam, const Vec3& target, double halfAngleDegrees)
{
  Lens lens;
  cam->GetPosition(lens.Eye.data());
  lens.Axis = Unit(Sub(target, lens.Eye));
  lens.HalfAngle = halfAngleDegrees;
  lens.Cone = vtkSmartPointer<vtkCone>::New();
  lens.Cone->SetAngle(halfAngleDegrees);
  vtkNew<vtkTransform> t;
  t->PostMultiply();
  t->Translate(-lens.Eye[0], -lens.Eye[1], -lens.Eye[2]);
  const Vec3 x = { 1.0, 0.0, 0.0 };
  const Vec3 axis = Cross(lens.Axis, x);
  const double angle = vtkMath::DegreesFromRadians(std::acos(std::clamp(Dot(lens.Axis, x), -1.0, 1.0)));
  if (Norm(axis) > 1e-9)
  {
    t->RotateWXYZ(angle, axis[0], axis[1], axis[2]);
  }
  lens.Cone->SetTransform(t);
  return lens;
}

vtkSmartPointer<vtkPolyData> ClipByLens(vtkPolyData* input, const Lens& lens, bool keepInside)
{
  vtkNew<vtkClipPolyData> clip;
  clip->SetInputData(input);
  clip->SetClipFunction(lens.Cone);
  clip->SetInsideOut(keepInside);
  clip->Update();
  vtkSmartPointer<vtkPolyData> out = clip->GetOutput();
  return out;
}

void AddLensFrame(vtkRenderer* ren, const Lens& lens, vtkCamera* cam, double distance)
{
  const Vec3 center = Add(lens.Eye, Mul(lens.Axis, distance));
  const double radius = distance * std::tan(vtkMath::RadiansFromDegrees(lens.HalfAngle));
  double up[3];
  cam->GetViewUp(up);
  Vec3 v = Unit(Sub({ up[0], up[1], up[2] }, Mul(lens.Axis, Dot({ up[0], up[1], up[2] }, lens.Axis))));
  Vec3 h = Unit(Cross(lens.Axis, v));

  auto place = [&](vtkPolyDataAlgorithm* source, const Vec3& c) {
    vtkNew<vtkTransform> t;
    const double m[16] = { h[0], v[0], lens.Axis[0], c[0], h[1], v[1], lens.Axis[1], c[1], h[2],
      v[2], lens.Axis[2], c[2], 0, 0, 0, 1 };
    t->SetMatrix(m);
    vtkNew<vtkTransformFilter> xf;
    xf->SetInputConnection(source->GetOutputPort());
    xf->SetTransform(t);
    vtkNew<vtkPolyDataNormals> normals;
    normals->SetInputConnection(xf->GetOutputPort());
    normals->SplittingOff();
    normals->Update();
    vtkSmartPointer<vtkPolyData> out = normals->GetOutput();
    return out;
  };

  vtkNew<vtkParametricTorus> torus;
  torus->SetRingRadius(radius);
  torus->SetCrossSectionRadius(radius * 0.016);
  vtkNew<vtkParametricFunctionSource> ring;
  ring->SetParametricFunction(torus);
  ring->SetUResolution(360);
  ring->SetVResolution(16);
  auto ringActor = MakeActor(place(ring, center));
  Pbr(ringActor, 0.62, 0.03, 0.03, 0.28);
  ringActor->GetProperty()->SetCoatStrength(0.8);
  ringActor->GetProperty()->SetCoatRoughness(0.1);
  ren->AddActor(ringActor);

  const Vec3 handles[2] = { Add(center, Mul(h, -radius)), Add(center, Mul(v, -radius)) };
  for (const auto& c : handles)
  {
    vtkNew<vtkParametricEllipsoid> shape;
    shape->SetXRadius(radius * 0.085);
    shape->SetYRadius(radius * 0.055);
    shape->SetZRadius(radius * 0.02);
    vtkNew<vtkParametricFunctionSource> source;
    source->SetParametricFunction(shape);
    source->SetUResolution(48);
    source->SetVResolution(24);
    auto actor = MakeActor(place(source, c));
    Pbr(actor, 0.12, 0.13, 0.15, 0.3);
    actor->GetProperty()->SetCoatStrength(1.0);
    actor->GetProperty()->SetCoatRoughness(0.05);
    ren->AddActor(actor);
  }
}

struct Probe
{
  Vec3 Center;
  Vec3 U;
  Vec3 V;
  double HalfU;
  double HalfV;
};

vtkSmartPointer<vtkImageData> LicTexture(const Sample& s, const Probe& probe, int n,
  vtkLookupTable* lut, double vorticityHi)
{
  const int w = n;
  const int h = static_cast<int>(n * probe.HalfV / probe.HalfU);
  std::vector<float> fx(static_cast<size_t>(w * h)), fy(fx.size()), mag(fx.size()), vort(fx.size());
  std::vector<unsigned char> inside(fx.size(), 0);
  const double du = 2.0 * probe.HalfU / w;
  for (int j = 0; j < h; ++j)
  {
    for (int i = 0; i < w; ++i)
    {
      const Vec3 p = Add(probe.Center,
        Add(Mul(probe.U, -probe.HalfU + (i + 0.5) * du), Mul(probe.V, -probe.HalfV + (j + 0.5) * du)));
      double vel[3];
      double vof = 0.0;
      double omega[3];
      const size_t id = static_cast<size_t>(j * w + i);
      if (!s.G.Sample<1>(s.Vof, p, &vof) || vof < 0.5)
      {
        continue;
      }
      inside[id] = 1;
      s.G.Sample<3>(s.Velocity, p, vel);
      s.G.Sample<3>(s.Vorticity, p, omega);
      const Vec3 v = { vel[0], vel[1], vel[2] };
      fx[id] = static_cast<float>(Dot(v, probe.U));
      fy[id] = static_cast<float>(Dot(v, probe.V));
      mag[id] = static_cast<float>(std::hypot(fx[id], fy[id]));
      vort[id] = static_cast<float>(std::sqrt(omega[0] * omega[0] + omega[1] * omega[1] + omega[2] * omega[2]));
    }
  }

  std::mt19937 rng(7);
  std::uniform_real_distribution<float> noiseDist(0.0f, 1.0f);
  std::vector<float> noise(fx.size());
  for (auto& x : noise)
  {
    x = noiseDist(rng);
  }

  auto sampleField = [&](double x, double y, float& ox, float& oy) {
    const int i = std::clamp(static_cast<int>(x), 0, w - 2);
    const int j = std::clamp(static_cast<int>(y), 0, h - 2);
    const float a = static_cast<float>(std::clamp(x - i, 0.0, 1.0));
    const float b = static_cast<float>(std::clamp(y - j, 0.0, 1.0));
    auto at = [&](const std::vector<float>& f, int ii, int jj) { return f[static_cast<size_t>(jj * w + ii)]; };
    ox = (1 - a) * (1 - b) * at(fx, i, j) + a * (1 - b) * at(fx, i + 1, j) + (1 - a) * b * at(fx, i, j + 1) +
      a * b * at(fx, i + 1, j + 1);
    oy = (1 - a) * (1 - b) * at(fy, i, j) + a * (1 - b) * at(fy, i + 1, j) + (1 - a) * b * at(fy, i, j + 1) +
      a * b * at(fy, i + 1, j + 1);
  };

  auto lic = [&](const std::vector<float>& input, int halfLength) {
    std::vector<float> out(input.size(), 0.0f);
#pragma omp parallel for schedule(dynamic, 8)
    for (int j = 0; j < h; ++j)
    {
      for (int i = 0; i < w; ++i)
      {
        const size_t id = static_cast<size_t>(j * w + i);
        if (!inside[id])
        {
          continue;
        }
        double sum = input[id];
        double weight = 1.0;
        for (int dir = -1; dir <= 1; dir += 2)
        {
          double x = i + 0.5;
          double y = j + 0.5;
          for (int k = 1; k <= halfLength; ++k)
          {
            float vx;
            float vy;
            sampleField(x - 0.5, y - 0.5, vx, vy);
            const double m = std::hypot(vx, vy);
            if (m < 1e-6)
            {
              break;
            }
            const double mx = x + dir * 0.5 * vx / m * 0.6;
            const double my = y + dir * 0.5 * vy / m * 0.6;
            sampleField(mx - 0.5, my - 0.5, vx, vy);
            const double m2 = std::hypot(vx, vy);
            if (m2 < 1e-6)
            {
              break;
            }
            x += dir * vx / m2 * 0.6;
            y += dir * vy / m2 * 0.6;
            const int ii = static_cast<int>(x);
            const int jj = static_cast<int>(y);
            if (ii < 0 || jj < 0 || ii >= w || jj >= h || !inside[static_cast<size_t>(jj * w + ii)])
            {
              break;
            }
            const double kw = 0.5 + 0.5 * std::cos(vtkMath::Pi() * k / (halfLength + 1));
            sum += kw * input[static_cast<size_t>(jj * w + ii)];
            weight += kw;
          }
        }
        out[id] = static_cast<float>(sum / weight);
      }
    }
    return out;
  };

  const int halfLength = n / 28;
  auto pass1 = lic(noise, halfLength);
  auto pass2 = lic(pass1, halfLength / 2);

  std::vector<float> values;
  for (size_t i = 0; i < pass2.size(); ++i)
  {
    if (inside[i])
    {
      values.push_back(pass2[i]);
    }
  }
  std::sort(values.begin(), values.end());
  const float lo = values.empty() ? 0.0f : values[values.size() / 100];
  const float hi = values.empty() ? 1.0f : values[values.size() * 99 / 100];

  auto image = vtkSmartPointer<vtkImageData>::New();
  image->SetDimensions(w, h, 1);
  image->AllocateScalars(VTK_UNSIGNED_CHAR, 3);
  auto* px = static_cast<unsigned char*>(image->GetScalarPointer());
  for (size_t id = 0; id < pass2.size(); ++id)
  {
    double rgb[3] = { 0.0, 0.0, 0.0 };
    if (inside[id])
    {
      const double t = std::clamp((pass2[id] - lo) / std::max(1e-6f, hi - lo), 0.0f, 1.0f);
      lut->GetColor(std::min(static_cast<double>(vort[id]), vorticityHi), rgb);
      const double shade = 0.36 + 1.05 * t;
      for (int k = 0; k < 3; ++k)
      {
        rgb[k] = std::clamp(rgb[k] * shade + 0.10 * t * t, 0.0, 1.0);
      }
    }
    for (int k = 0; k < 3; ++k)
    {
      px[id * 3 + k] = static_cast<unsigned char>(255.0 * std::pow(rgb[k], 1.0) + 0.5);
    }
  }
  return image;
}

vtkSmartPointer<vtkPolyData> ProbeSurface(const Sample& s, const Probe& probe, int resolution)
{
  vtkNew<vtkPlaneSource> plane;
  const Vec3 o = Sub(Sub(probe.Center, Mul(probe.U, probe.HalfU)), Mul(probe.V, probe.HalfV));
  const Vec3 p1 = Add(o, Mul(probe.U, 2.0 * probe.HalfU));
  const Vec3 p2 = Add(o, Mul(probe.V, 2.0 * probe.HalfV));
  plane->SetOrigin(o[0], o[1], o[2]);
  plane->SetPoint1(p1[0], p1[1], p1[2]);
  plane->SetPoint2(p2[0], p2[1], p2[2]);
  plane->SetResolution(resolution, static_cast<int>(resolution * probe.HalfV / probe.HalfU));
  plane->Update();
  vtkNew<vtkPolyData> surface;
  surface->DeepCopy(plane->GetOutput());
  vtkNew<vtkFloatArray> vof;
  vof->SetName("vof");
  vof->SetNumberOfTuples(surface->GetNumberOfPoints());
  for (vtkIdType i = 0; i < surface->GetNumberOfPoints(); ++i)
  {
    Vec3 p;
    surface->GetPoint(i, p.data());
    double value = 0.0;
    s.G.Sample<1>(s.Vof, p, &value);
    vof->SetValue(i, static_cast<float>(value));
  }
  surface->GetPointData()->SetScalars(vof);
  vtkNew<vtkClipPolyData> clip;
  clip->SetInputData(surface);
  clip->SetValue(0.5);
  clip->Update();
  vtkSmartPointer<vtkPolyData> out = clip->GetOutput();
  out->GetPointData()->SetScalars(nullptr);
  return out;
}

vtkSmartPointer<vtkPolyData> PressureShell(const Sample& s, double value)
{
  vtkNew<vtkImageData> image;
  image->CopyStructure(s.Flow);
  image->GetPointData()->SetScalars(s.Flow->GetPointData()->GetArray("pressure"));
  vtkNew<vtkFlyingEdges3D> contour;
  contour->SetInputData(image);
  contour->SetValue(0, value);
  contour->ComputeNormalsOff();
  contour->ComputeScalarsOff();
  contour->Update();
  vtkNew<vtkPolyData> shell;
  shell->ShallowCopy(contour->GetOutput());
  vtkNew<vtkFloatArray> vof;
  vof->SetNumberOfTuples(shell->GetNumberOfPoints());
  for (vtkIdType i = 0; i < shell->GetNumberOfPoints(); ++i)
  {
    Vec3 p;
    shell->GetPoint(i, p.data());
    double f = 0.0;
    s.G.Sample<1>(s.Vof, p, &f);
    vof->SetValue(i, static_cast<float>(f));
  }
  shell->GetPointData()->SetScalars(vof);
  vtkNew<vtkClipPolyData> clip;
  clip->SetInputData(shell);
  clip->SetValue(0.6);
  clip->Update();
  vtkNew<vtkPolyData> inside;
  inside->CopyStructure(clip->GetOutput());
  return SmoothNormals(inside, 15);
}

struct View
{
  Vec3 Focal;
  Vec3 Dir;
  Vec3 Up;
  double Distance;
  Vec3 LensTarget;
  double LensAngle;
};

void Place(vtkRenderer* ren, const View& v)
{
  Look(ren, v.Focal.data(), v.Dir.data(), v.Up.data(), v.Distance, 30.0);
}

void AddWall(vtkRenderer* ren, vtkPolyData* wall, double opacity, double r, double g, double b)
{
  auto actor = MakeActor(wall);
  Pbr(actor, r, g, b, 0.35);
  actor->GetProperty()->SetOpacity(opacity);
  actor->GetProperty()->SetCoatStrength(0.6);
  actor->GetProperty()->SetCoatRoughness(0.15);
  ren->AddActor(actor);
}

vtkSmartPointer<vtkActor> LineActor(vtkPolyData* lines, vtkLookupTable* lut, double width)
{
  auto actor = MakeActor(lines, lut, "speed");
  auto* p = actor->GetProperty();
  p->SetRenderLinesAsTubes(true);
  p->SetLineWidth(width);
  p->SetInterpolationToPBR();
  p->SetRoughness(0.35);
  p->SetMetallic(0.0);
  return actor;
}

View DefaultView(const Sample& s)
{
  double b[6];
  s.Wall->GetBounds(b);
  View v;
  v.Focal = { 0.5 * (b[0] + b[1]), 0.5 * (b[2] + b[3]), 0.5 * (b[4] + b[5]) };
  v.Dir = { 0.0, 0.0, -1.0 };
  v.Up = { 0.0, 1.0, 0.0 };
  v.Distance = 2.2 * std::max({ b[1] - b[0], b[3] - b[2], b[5] - b[4] });
  v.LensTarget = s.SacCenter;
  v.LensAngle = vtkMath::DegreesFromRadians(std::atan(1.35 * s.SacRadius / v.Distance));
  return v;
}

void Preview(const std::string& name, int frame)
{
  auto s = Load(name, frame);
  auto lines = Streamlines(s, 600, 3);
  auto lut = VelocityRamp(0.0, 0.7 * s.SpeedHi);
  const Vec3 dirs[6] = { { 0, 0, -1 }, { 0, 0, 1 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
  const Vec3 ups[6] = { { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } };
  vtkNew<vtkRenderWindow> win;
  win->SetSize(1920, 720);
  win->SetMultiSamples(4);
  win->ShowWindowOff();
  win->UseOffScreenBuffersOn();
  std::vector<vtkSmartPointer<vtkRenderer>> renderers;
  for (int k = 0; k < 6; ++k)
  {
    auto ren = vtkSmartPointer<vtkRenderer>::New();
    ren->SetViewport((k % 3) / 3.0, (k / 3) / 2.0, (k % 3 + 1) / 3.0, (k / 3 + 1) / 2.0);
    PaperBackground(ren);
    StudioLighting(ren);
    AddWall(ren, s.Wall, 0.3, 0.1, 0.25, 0.5);
    ren->AddActor(LineActor(lines, lut, 2.0));
    win->AddRenderer(ren);
    auto v = DefaultView(s);
    v.Dir = dirs[k];
    v.Up = ups[k];
    Place(ren, v);
    renderers.push_back(ren);
  }
  Save(win, "preview-" + name + ".png");
}

View SampleView(const Sample& s, int argc, char* argv[], int first)
{
  auto v = DefaultView(s);
  auto arg = [&](int i, double fallback) { return argc > first + i ? std::atof(argv[first + i]) : fallback; };
  v.Dir = Unit({ arg(0, v.Dir[0]), arg(1, v.Dir[1]), arg(2, v.Dir[2]) });
  v.Up = { arg(3, v.Up[0]), arg(4, v.Up[1]), arg(5, v.Up[2]) };
  v.Distance *= arg(6, 1.0);
  v.Focal = Add(v.Focal, { arg(7, 0.0), arg(8, 0.0), arg(9, 0.0) });
  v.LensTarget = Add(v.LensTarget, { arg(10, 0.0), arg(11, 0.0), arg(12, 0.0) });
  v.LensAngle = arg(13, 1.0) * vtkMath::DegreesFromRadians(std::atan(1.35 * s.SacRadius / v.Distance));
  return v;
}

Probe ViewAlignedProbe(vtkCamera* cam, const View& v, double half)
{
  Probe probe;
  probe.Center = v.LensTarget;
  double up[3];
  cam->GetViewUp(up);
  const Vec3 n = Unit(v.Dir);
  probe.V = Unit(Sub({ up[0], up[1], up[2] }, Mul(n, Dot({ up[0], up[1], up[2] }, n))));
  probe.U = Unit(Cross(probe.V, n));
  probe.HalfU = half;
  probe.HalfV = half;
  return probe;
}

void FlowLensLic(const Sample& s, const View& v, const std::string& out)
{
  auto lines = Streamlines(s, 70, 11);
  auto lut = VelocityRamp(0.0, 0.7 * s.SpeedHi);

  vtkNew<vtkRenderer> ren;
  PaperBackground(ren);
  StudioLighting(ren);
  auto win = MakeWindow(ren);
  Place(ren, v);
  auto* cam = ren->GetActiveCamera();
  auto lens = MakeLens(cam, v.LensTarget, v.LensAngle);

  const double distance = Norm(Sub(v.LensTarget, lens.Eye));
  const double half = distance * std::tan(vtkMath::RadiansFromDegrees(v.LensAngle)) * 2.0;
  auto probe = ViewAlignedProbe(cam, v, half);

  double vortHi = 0.0;
  for (size_t i = 0; i < s.Vof.size(); ++i)
  {
    if (s.Vof[i] > 0.5f)
    {
      const float* o = &s.Vorticity[i * 3];
      vortHi = std::max(vortHi, static_cast<double>(std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2])));
    }
  }
  vortHi *= 0.35;
  auto vortLut = Ramp({ { 0.0, 0.12, 0.20, 0.95 }, { 0.45, 0.55, 0.45, 0.98 }, { 0.75, 0.95, 0.35, 0.55 },
                        { 1.0, 1.0, 0.25, 0.10 } },
    0.0, vortHi);
  auto licImage = LicTexture(s, probe, 1400, vortLut, vortHi);
  auto plane = ClipByLens(ProbeSurface(s, probe, 400), lens, true);
  vtkNew<vtkTexture> texture;
  texture->SetInputData(licImage);
  texture->InterpolateOn();
  texture->MipmapOn();
  auto planeActor = MakeActor(plane);
  planeActor->SetTexture(texture);
  planeActor->GetProperty()->SetInterpolationToFlat();
  planeActor->GetProperty()->SetAmbient(1.0);
  planeActor->GetProperty()->SetDiffuse(0.0);
  planeActor->GetProperty()->SetSpecular(0.0);
  ren->AddActor(planeActor);

  auto outside = ClipByLens(lines, lens, false);
  AddIllustrativeLines(ren, outside, lut, 0.06);

  vtkNew<vtkClipPolyData> wallClip;
  wallClip->SetInputData(s.Wall);
  wallClip->SetClipFunction(lens.Cone);
  wallClip->GenerateClippedOutputOn();
  wallClip->Update();
  AddWall(ren, wallClip->GetOutput(), 0.42, 0.08, 0.22, 0.48);
  AddWall(ren, wallClip->GetClippedOutput(), 0.16, 0.55, 0.70, 0.88);

  AddLensFrame(ren, lens, cam, distance * 0.45);
  ren->ResetCameraClippingRange();
  Save(win, out);
}

void FlowLensPressure(const Sample& s, const View& v, const std::string& out)
{
  auto lines = Streamlines(s, 90, 5);
  auto lut = VelocityRamp(0.0, 0.7 * s.SpeedHi);

  vtkNew<vtkRenderer> ren;
  PaperBackground(ren);
  StudioLighting(ren);
  auto win = MakeWindow(ren);
  Place(ren, v);
  auto* cam = ren->GetActiveCamera();
  auto lens = MakeLens(cam, v.LensTarget, v.LensAngle);
  const double distance = Norm(Sub(v.LensTarget, lens.Eye));

  std::vector<float> inFluid;
  for (size_t i = 0; i < s.Vof.size(); ++i)
  {
    double x[3];
    s.Flow->GetPoint(static_cast<vtkIdType>(i), x);
    if (s.Vof[i] > 0.9f && lens.Cone->FunctionValue(x) < 0.0)
    {
      inFluid.push_back(s.Pressure[i]);
    }
  }
  std::sort(inFluid.begin(), inFluid.end());
  const double plo = inFluid[inFluid.size() * 5 / 100];
  const double phi = inFluid[inFluid.size() * 97 / 100];
  auto plut = PressureRamp(inFluid[inFluid.size() * 10 / 100], inFluid[inFluid.size() * 90 / 100]);
  const double levels[5] = { 0.10, 0.30, 0.50, 0.70, 0.90 };
  for (double t : levels)
  {
    const double value = inFluid[static_cast<size_t>(inFluid.size() * t)];
    auto shell = ClipByLens(PressureShell(s, value), lens, true);
    double rgb[3];
    plut->GetColor(value, rgb);
    auto actor = MakeActor(shell);
    Pbr(actor, rgb[0], rgb[1], rgb[2], 0.3);
    actor->GetProperty()->SetOpacity(0.32);
    ren->AddActor(actor);
    std::cout << "  pressure shell " << value << " Pa\n";
  }

  auto inside = ClipByLens(lines, lens, true);
  auto insideActor = MakeActor(inside);
  insideActor->GetProperty()->SetColor(1.0, 1.0, 1.0);
  insideActor->GetProperty()->SetOpacity(0.35);
  insideActor->GetProperty()->SetRenderLinesAsTubes(true);
  insideActor->GetProperty()->SetLineWidth(2.0);
  ren->AddActor(insideActor);

  auto outside = ClipByLens(lines, lens, false);
  AddIllustrativeLines(ren, outside, lut, 0.06);

  vtkNew<vtkClipPolyData> wallClip;
  wallClip->SetInputData(s.Wall);
  wallClip->SetClipFunction(lens.Cone);
  wallClip->GenerateClippedOutputOn();
  wallClip->Update();
  AddWall(ren, wallClip->GetOutput(), 0.40, 0.08, 0.22, 0.48);
  AddWall(ren, wallClip->GetClippedOutput(), 0.14, 0.75, 0.85, 0.95);

  AddLensFrame(ren, lens, cam, distance * 0.45);
  ren->ResetCameraClippingRange();
  Save(win, out);
  std::cout << "  pressure range " << plo << " .. " << phi << " Pa\n";
}

void Hero(const Sample& s, const View& v, const std::string& out)
{
  auto lines = Streamlines(s, 650, 21);
  auto lut = Ramp({ { 0.0, 0.05, 0.25, 0.85 }, { 0.3, 0.10, 0.65, 0.95 }, { 0.6, 0.95, 0.85, 0.40 },
                    { 0.85, 1.00, 0.45, 0.10 }, { 1.0, 0.95, 0.12, 0.08 } },
    0.0, s.SpeedHi);

  vtkNew<vtkRenderer> ren;
  DarkBackground(ren);
  StudioLighting(ren, 1.2);
  auto tubes = Tubes(lines, 0.032, 10);
  auto tubeActor = MakeActor(tubes, lut, "speed");
  tubeActor->GetProperty()->SetInterpolationToPBR();
  tubeActor->GetProperty()->SetRoughness(0.3);
  tubeActor->GetProperty()->SetCoatStrength(0.5);
  tubeActor->GetProperty()->SetCoatRoughness(0.1);
  ren->AddActor(tubeActor);

  auto wall = MakeActor(s.Wall);
  Pbr(wall, 0.82, 0.88, 0.95, 0.08);
  wall->GetProperty()->SetOpacity(0.18);
  wall->GetProperty()->SetCoatStrength(1.0);
  wall->GetProperty()->SetCoatRoughness(0.02);
  ren->AddActor(wall);

  auto win = MakeWindow(ren);
  Place(ren, v);
  Save(win, out);
}

vtkSmartPointer<vtkPolyData> ReadWallField(const std::string& name, const std::string& file)
{
  vtkNew<vtkXMLUnstructuredGridReader> reader;
  reader->SetFileName(
    Data("zenodo-15468921/direct/" + name + "/post/convert_WSS/output/para/" + file).c_str());
  vtkNew<vtkDataSetSurfaceFilter> surface;
  surface->SetInputConnection(reader->GetOutputPort());
  vtkNew<vtkCellDataToPointData> toPoints;
  toPoints->SetInputConnection(surface->GetOutputPort());
  toPoints->Update();
  vtkNew<vtkPolyData> wall;
  wall->ShallowCopy(toPoints->GetOutput());
  vtkSmartPointer<vtkPolyData> out = SmoothNormals(wall, 10);
  out->GetPointData()->AddArray(toPoints->GetOutput()->GetPointData()->GetArray(0));
  return out;
}

void WallShear(const Sample& s, const View& v, const std::string& out)
{
  auto wall = ReadWallField(s.Name, "TAWSS_0.vtu");
  auto* field = wall->GetPointData()->GetArray("WSS(Pa)");
  std::vector<double> values;
  for (vtkIdType i = 0; i < field->GetNumberOfTuples(); ++i)
  {
    values.push_back(field->GetTuple1(i));
  }
  std::sort(values.begin(), values.end());
  const double hi = values[values.size() * 97 / 100];
  auto lut = WallRamp(0.0, hi);
  vtkNew<vtkSphere> region;
  region->SetCenter(s.SacCenter.data());
  region->SetRadius(5.0);
  vtkNew<vtkClipPolyData> clip;
  clip->SetInputData(wall);
  clip->SetClipFunction(region);
  clip->InsideOutOn();
  clip->Update();
  auto actor = MakeActor(clip->GetOutput(), lut, "WSS(Pa)");
  actor->GetProperty()->SetInterpolationToPBR();
  actor->GetProperty()->SetRoughness(0.42);
  actor->GetProperty()->SetCoatStrength(0.7);
  actor->GetProperty()->SetCoatRoughness(0.08);

  vtkNew<vtkRenderer> ren;
  DarkBackground(ren);
  StudioLighting(ren, 1.1);
  ren->AddActor(actor);
  auto glass = MakeActor(s.Wall);
  Pbr(glass, 0.82, 0.88, 0.95, 0.08);
  glass->GetProperty()->SetOpacity(0.12);
  glass->GetProperty()->SetCoatStrength(1.0);
  glass->GetProperty()->SetCoatRoughness(0.02);
  ren->AddActor(glass);
  auto win = MakeWindow(ren);
  Place(ren, v);
  Save(win, out);
  std::cout << "  TAWSS color range 0 .. " << hi << " Pa\n";
}
}

int main(int argc, char* argv[])
{
  if (argc < 4)
  {
    std::cerr << "usage: aneurysm <data dir> <out dir> <preview|lic|pressure|hero|wss> [sample] [frame]"
                 " [dir xyz] [up xyz] [distance scale] [focal offset xyz] [lens offset xyz] [lens angle]\n";
    return 1;
  }
  bf::DataRoot = argv[1];
  bf::OutDir = argv[2];
  const std::string mode = argv[3];
  const std::string sample = argc > 4 ? argv[4] : "sampleA";
  const int frame = argc > 5 ? std::atoi(argv[5]) : 0;

  vtkObjectFactory::SetPreferences("RenderingBackend=WebGPU");

  if (mode == "preview")
  {
    Preview(sample, frame);
    return 0;
  }
  auto s = Load(sample, frame);
  auto view = SampleView(s, argc, argv, 6);
  if (mode == "lic")
  {
    FlowLensLic(s, view, "aneurysm-flowlens-lic.png");
  }
  else if (mode == "pressure")
  {
    FlowLensPressure(s, view, "aneurysm-flowlens-pressure.png");
  }
  else if (mode == "hero")
  {
    Hero(s, view, "aneurysm-streamlines.png");
  }
  else if (mode == "wss")
  {
    WallShear(s, view, "aneurysm-wall-shear.png");
  }
  return 0;
}
