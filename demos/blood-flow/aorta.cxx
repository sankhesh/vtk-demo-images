#include "Common.h"
#include "FlowField.h"

#include "vtkCellArray.h"
#include "vtkCellData.h"
#include "vtkFloatArray.h"
#include "vtkGenericCell.h"
#include "vtkGlyph3DMapper.h"
#include "vtkImageData.h"
#include "vtkObjectFactory.h"
#include "vtkPlaneSource.h"
#include "vtkPointData.h"
#include "vtkPoints.h"
#include "vtkPolyDataNormals.h"
#include "vtkSphereSource.h"
#include "vtkStaticCellLocator.h"
#include "vtkUnstructuredGrid.h"
#include "vtkWindowedSincPolyDataFilter.h"
#include "vtkXMLImageDataReader.h"
#include "vtkXMLPolyDataReader.h"
#include "vtkXMLUnstructuredGridReader.h"

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <random>
#include <thread>

namespace
{
using namespace bf;

constexpr double SolverDt = 0.000937;
constexpr double Period = 1000 * SolverDt;

std::string Case(const std::string& rel)
{
  return Data("vmr/0012_H_AO_H/" + rel);
}

class Flow
{
public:
  void Load()
  {
    vtkNew<vtkXMLUnstructuredGridReader> reader;
    reader->SetFileName(Case("prepared/mesh.vtu").c_str());
    reader->Update();
    this->Mesh = reader->GetOutput();
    this->NumPoints = this->Mesh->GetNumberOfPoints();

    std::ifstream info(Case("prepared/velocity.txt"));
    int frames = 0;
    vtkIdType points = 0;
    info >> points >> frames;
    std::vector<int> steps(static_cast<size_t>(frames));
    for (auto& step : steps)
    {
      info >> step;
    }
    this->NumFrames = frames;
    this->FrameDt = (steps[1] - steps[0]) * SolverDt;
    this->Phase0 = (steps[0] % 1000) * SolverDt;

    this->V.resize(static_cast<size_t>(frames) * points * 3);
    std::ifstream raw(Case("prepared/velocity.f32"), std::ios::binary);
    raw.read(reinterpret_cast<char*>(this->V.data()),
      static_cast<std::streamsize>(this->V.size() * sizeof(float)));

    this->Points.resize(static_cast<size_t>(points) * 3);
    for (vtkIdType i = 0; i < points; ++i)
    {
      this->Mesh->GetPoint(i, &this->Points[static_cast<size_t>(i) * 3]);
    }
    const vtkIdType cells = this->Mesh->GetNumberOfCells();
    this->Tets.resize(static_cast<size_t>(cells) * 4);
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; c < cells; ++c)
    {
      this->Mesh->GetCellPoints(c, ids);
      for (int k = 0; k < 4; ++k)
      {
        this->Tets[static_cast<size_t>(c) * 4 + k] = static_cast<int>(ids->GetId(k));
      }
    }

    this->Locator = vtkSmartPointer<vtkStaticCellLocator>::New();
    this->Locator->SetDataSet(this->Mesh);
    this->Locator->SetNumberOfCellsPerNode(12);
    this->Locator->BuildLocator();
    std::cout << "flow: " << points << " points, " << cells << " tets, " << frames
              << " frames, frame dt " << this->FrameDt << " s, phase0 " << this->Phase0 << " s\n";
  }

  bool Barycentric(vtkIdType cell, const Vec3& x, double w[4]) const
  {
    const int* t = &this->Tets[static_cast<size_t>(cell) * 4];
    const double* p0 = &this->Points[static_cast<size_t>(t[0]) * 3];
    double m[3][3];
    for (int k = 0; k < 3; ++k)
    {
      const double* pk = &this->Points[static_cast<size_t>(t[k + 1]) * 3];
      for (int r = 0; r < 3; ++r)
      {
        m[r][k] = pk[r] - p0[r];
      }
    }
    const double b[3] = { x[0] - p0[0], x[1] - p0[1], x[2] - p0[2] };
    const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
      m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    if (std::abs(det) < 1e-30)
    {
      return false;
    }
    double s[3];
    for (int k = 0; k < 3; ++k)
    {
      double mk[3][3];
      for (int r = 0; r < 3; ++r)
      {
        for (int c = 0; c < 3; ++c)
        {
          mk[r][c] = c == k ? b[r] : m[r][c];
        }
      }
      s[k] = (mk[0][0] * (mk[1][1] * mk[2][2] - mk[1][2] * mk[2][1]) -
               mk[0][1] * (mk[1][0] * mk[2][2] - mk[1][2] * mk[2][0]) +
               mk[0][2] * (mk[1][0] * mk[2][1] - mk[1][1] * mk[2][0])) /
        det;
    }
    w[1] = s[0];
    w[2] = s[1];
    w[3] = s[2];
    w[0] = 1.0 - s[0] - s[1] - s[2];
    const double eps = -1e-7;
    return w[0] >= eps && w[1] >= eps && w[2] >= eps && w[3] >= eps;
  }

  struct Cursor
  {
    vtkIdType Cell = -1;
    vtkSmartPointer<vtkGenericCell> Scratch = vtkSmartPointer<vtkGenericCell>::New();
  };

  bool Locate(const Vec3& x, Cursor& cursor, double w[4]) const
  {
    if (cursor.Cell >= 0 && this->Barycentric(cursor.Cell, x, w))
    {
      return true;
    }
    double pcoords[3];
    double weights[4];
    int subId = 0;
    double p[3] = { x[0], x[1], x[2] };
    const vtkIdType cell = this->Locator->FindCell(p, 0.0, cursor.Scratch, subId, pcoords, weights);
    if (cell < 0)
    {
      return false;
    }
    cursor.Cell = cell;
    return this->Barycentric(cell, x, w) || (std::copy(weights, weights + 4, w), true);
  }

  double FramePosition(double phase) const
  {
    const double cycle = (this->NumFrames - 1);
    double f = (phase - this->Phase0) / this->FrameDt;
    f = std::fmod(f, cycle);
    if (f < 0.0)
    {
      f += cycle;
    }
    return f;
  }

  bool Velocity(const Vec3& x, double phase, Cursor& cursor, Vec3& out) const
  {
    double w[4];
    if (!this->Locate(x, cursor, w))
    {
      return false;
    }
    const double f = this->FramePosition(phase);
    const int f0 = std::min(static_cast<int>(f), this->NumFrames - 2);
    const double a = f - f0;
    const int* t = &this->Tets[static_cast<size_t>(cursor.Cell) * 4];
    out = { 0.0, 0.0, 0.0 };
    for (int k = 0; k < 4; ++k)
    {
      const float* v0 = &this->V[(static_cast<size_t>(f0) * this->NumPoints + t[k]) * 3];
      const float* v1 = &this->V[(static_cast<size_t>(f0 + 1) * this->NumPoints + t[k]) * 3];
      for (int c = 0; c < 3; ++c)
      {
        out[c] += w[k] * ((1.0 - a) * v0[c] + a * v1[c]);
      }
    }
    return true;
  }

  double MeanSpeed(int frame) const
  {
    double sum = 0.0;
    for (vtkIdType i = 0; i < this->NumPoints; ++i)
    {
      const float* v = &this->V[(static_cast<size_t>(frame) * this->NumPoints + i) * 3];
      sum += std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    }
    return sum / this->NumPoints;
  }

  double FramePhase(int frame) const
  {
    return std::fmod(this->Phase0 + frame * this->FrameDt, Period);
  }

  vtkSmartPointer<vtkUnstructuredGrid> Mesh;
  vtkSmartPointer<vtkStaticCellLocator> Locator;
  std::vector<float> V;
  std::vector<double> Points;
  std::vector<int> Tets;
  vtkIdType NumPoints = 0;
  int NumFrames = 0;
  double FrameDt = 0.0;
  double Phase0 = 0.0;
};

struct Path
{
  std::vector<Vec3> X;
  std::vector<float> Speed;
  std::vector<float> Phase;
  int Seed = 0;
};

Path Integrate(const Flow& flow, const Vec3& start, double phase0, double duration, double dt)
{
  Path path;
  Flow::Cursor cursor;
  Vec3 x = start;
  double t = phase0;
  Vec3 v;
  if (!flow.Velocity(x, t, cursor, v))
  {
    return path;
  }
  path.X.push_back(x);
  path.Speed.push_back(static_cast<float>(Norm(v)));
  path.Phase.push_back(static_cast<float>(t));
  const int steps = static_cast<int>(duration / dt);
  for (int i = 0; i < steps; ++i)
  {
    Vec3 k1;
    Vec3 k2;
    Vec3 k3;
    Vec3 k4;
    if (!flow.Velocity(x, t, cursor, k1) || !flow.Velocity(Add(x, Mul(k1, 0.5 * dt)), t + 0.5 * dt, cursor, k2) ||
      !flow.Velocity(Add(x, Mul(k2, 0.5 * dt)), t + 0.5 * dt, cursor, k3) ||
      !flow.Velocity(Add(x, Mul(k3, dt)), t + dt, cursor, k4))
    {
      break;
    }
    x = Add(x, Mul(Add(Add(k1, Mul(k2, 2.0)), Add(Mul(k3, 2.0), k4)), dt / 6.0));
    t += dt;
    if (!flow.Velocity(x, t, cursor, v))
    {
      break;
    }
    path.X.push_back(x);
    path.Speed.push_back(static_cast<float>(Norm(v)));
    path.Phase.push_back(static_cast<float>(t));
  }
  return path;
}

std::vector<Path> IntegrateAll(const Flow& flow, const std::vector<Vec3>& seeds,
  const std::vector<double>& phases, const std::vector<double>& durations, double dt)
{
  std::vector<Path> paths(seeds.size());
  std::atomic<size_t> next{ 0 };
  const unsigned workers = std::max(1u, std::thread::hardware_concurrency());
  std::vector<std::thread> pool;
  for (unsigned w = 0; w < workers; ++w)
  {
    pool.emplace_back([&]() {
      for (size_t i = next++; i < seeds.size(); i = next++)
      {
        paths[i] = Integrate(flow, seeds[i], phases[i], durations[i], dt);
        paths[i].Seed = static_cast<int>(i);
      }
    });
  }
  for (auto& t : pool)
  {
    t.join();
  }
  return paths;
}

std::vector<Path> IntegrateAll(const Flow& flow, const std::vector<Vec3>& seeds,
  const std::vector<double>& phases, double duration, double dt)
{
  return IntegrateAll(flow, seeds, phases, std::vector<double>(seeds.size(), duration), dt);
}

vtkSmartPointer<vtkPolyData> ToPolyLines(const std::vector<Path>& paths, size_t minPoints = 3)
{
  vtkNew<vtkPoints> points;
  vtkNew<vtkCellArray> lines;
  vtkNew<vtkFloatArray> speed;
  speed->SetName("speed");
  vtkNew<vtkFloatArray> phase;
  phase->SetName("phase");
  for (const auto& p : paths)
  {
    if (p.X.size() < minPoints)
    {
      continue;
    }
    lines->InsertNextCell(static_cast<int>(p.X.size()));
    for (size_t i = 0; i < p.X.size(); ++i)
    {
      lines->InsertCellPoint(points->InsertNextPoint(p.X[i].data()));
      speed->InsertNextValue(p.Speed[i]);
      phase->InsertNextValue(p.Phase[i]);
    }
  }
  auto out = vtkSmartPointer<vtkPolyData>::New();
  out->SetPoints(points);
  out->SetLines(lines);
  out->GetPointData()->AddArray(speed);
  out->GetPointData()->AddArray(phase);
  return out;
}

vtkSmartPointer<vtkPolyData> Smooth(vtkPolyData* input, int iterations)
{
  vtkNew<vtkWindowedSincPolyDataFilter> relax;
  relax->SetInputData(input);
  relax->SetNumberOfIterations(iterations);
  relax->SetPassBand(0.05);
  relax->BoundarySmoothingOff();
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

vtkSmartPointer<vtkPolyData> ReadSurface(const std::string& file, int smoothing)
{
  vtkNew<vtkXMLPolyDataReader> reader;
  reader->SetFileName(Case(file).c_str());
  reader->Update();
  vtkNew<vtkPolyData> plain;
  plain->CopyStructure(reader->GetOutput());
  return Smooth(plain, smoothing);
}

struct Cap
{
  Vec3 Center;
  Vec3 Normal;
  Vec3 E1;
  Vec3 E2;
  double Radius;
};

Cap InflowCap(const Flow& flow)
{
  vtkNew<vtkXMLPolyDataReader> reader;
  reader->SetFileName(Case("inflow.vtp").c_str());
  reader->Update();
  auto* pd = reader->GetOutput();
  Cap cap;
  cap.Center = { 0, 0, 0 };
  for (vtkIdType i = 0; i < pd->GetNumberOfPoints(); ++i)
  {
    Vec3 p;
    pd->GetPoint(i, p.data());
    cap.Center = Add(cap.Center, p);
  }
  cap.Center = Mul(cap.Center, 1.0 / pd->GetNumberOfPoints());
  Vec3 n = { 0, 0, 0 };
  for (vtkIdType c = 0; c < pd->GetNumberOfCells(); ++c)
  {
    vtkNew<vtkIdList> ids;
    pd->GetCellPoints(c, ids);
    Vec3 a;
    Vec3 b;
    Vec3 d;
    pd->GetPoint(ids->GetId(0), a.data());
    pd->GetPoint(ids->GetId(1), b.data());
    pd->GetPoint(ids->GetId(2), d.data());
    n = Add(n, Cross(Sub(b, a), Sub(d, a)));
  }
  cap.Normal = Unit(n);
  Flow::Cursor cursor;
  Vec3 v;
  if (!flow.Velocity(Add(cap.Center, Mul(cap.Normal, 0.3)), 0.12, cursor, v))
  {
    cap.Normal = Mul(cap.Normal, -1.0);
  }
  cap.Radius = 0.0;
  for (vtkIdType i = 0; i < pd->GetNumberOfPoints(); ++i)
  {
    Vec3 p;
    pd->GetPoint(i, p.data());
    cap.Radius = std::max(cap.Radius, Norm(Sub(p, cap.Center)));
  }
  const Vec3 helper = std::abs(cap.Normal[0]) < 0.9 ? Vec3{ 1, 0, 0 } : Vec3{ 0, 1, 0 };
  cap.E1 = Unit(Cross(cap.Normal, helper));
  cap.E2 = Cross(cap.Normal, cap.E1);
  std::cout << "inflow cap center " << cap.Center[0] << " " << cap.Center[1] << " " << cap.Center[2]
            << " normal " << cap.Normal[0] << " " << cap.Normal[1] << " " << cap.Normal[2] << " radius "
            << cap.Radius << "\n";
  return cap;
}

std::vector<Vec3> DiskSeeds(const Cap& cap, int count, double fraction, double depth, unsigned seed)
{
  std::vector<Vec3> seeds;
  const double golden = vtkMath::Pi() * (3.0 - std::sqrt(5.0));
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> jitter(0.0, 2.0 * vtkMath::Pi());
  const double offset = jitter(rng);
  for (int i = 0; i < count; ++i)
  {
    const double r = fraction * cap.Radius * std::sqrt((i + 0.5) / count);
    const double a = offset + i * golden;
    seeds.push_back(Add(Add(cap.Center, Mul(cap.Normal, depth)),
      Add(Mul(cap.E1, r * std::cos(a)), Mul(cap.E2, r * std::sin(a)))));
  }
  return seeds;
}

double PeakPhase(const Flow& flow)
{
  int best = 0;
  double bestSpeed = 0.0;
  for (int f = 0; f < flow.NumFrames - 1; ++f)
  {
    const double s = flow.MeanSpeed(f);
    if (s > bestSpeed)
    {
      bestSpeed = s;
      best = f;
    }
  }
  std::cout << "peak mean speed " << bestSpeed << " cm/s at frame " << best << " phase "
            << flow.FramePhase(best) << " s\n";
  return flow.FramePhase(best);
}

struct Context
{
  vtkSmartPointer<vtkPolyData> Wall;
  vtkSmartPointer<vtkImageData> Mr;
};

Context LoadContext()
{
  Context c;
  c.Wall = ReadSurface("walls_combined.vtp", 15);
  vtkNew<vtkXMLImageDataReader> reader;
  reader->SetFileName(Case("OSMSC0095-cm.vti").c_str());
  reader->Update();
  c.Mr = reader->GetOutput();
  double b[6];
  c.Wall->GetBounds(b);
  std::cout << "wall bounds " << b[0] << ".." << b[1] << "  " << b[2] << ".." << b[3] << "  " << b[4]
            << ".." << b[5] << "\n";
  c.Mr->GetBounds(b);
  std::cout << "mr bounds " << b[0] << ".." << b[1] << "  " << b[2] << ".." << b[3] << "  " << b[4]
            << ".." << b[5] << "\n";
  return c;
}

vtkSmartPointer<vtkActor> MipBackdrop(vtkImageData* mr, int axis, double planeCoord, bool dark)
{
  int dims[3];
  mr->GetDimensions(dims);
  const int a = (axis + 1) % 3;
  const int b = (axis + 2) % 3;
  const int w = dims[a];
  const int h = dims[b];
  std::vector<float> mip(static_cast<size_t>(w * h), 0.0f);
  auto* scalars = mr->GetPointData()->GetScalars();
  for (int k = 0; k < dims[2]; ++k)
  {
    for (int j = 0; j < dims[1]; ++j)
    {
      for (int i = 0; i < dims[0]; ++i)
      {
        const int ijk[3] = { i, j, k };
        const vtkIdType id = (static_cast<vtkIdType>(k) * dims[1] + j) * dims[0] + i;
        const size_t pix = static_cast<size_t>(ijk[b] * w + ijk[a]);
        mip[pix] = std::max(mip[pix], static_cast<float>(scalars->GetTuple1(id)));
      }
    }
  }
  std::vector<float> sorted = mip;
  std::sort(sorted.begin(), sorted.end());
  const float hi = sorted[sorted.size() * 997 / 1000];
  const float lo = sorted[sorted.size() * 45 / 100];
  vtkNew<vtkImageData> image;
  image->SetDimensions(w, h, 1);
  image->AllocateScalars(VTK_UNSIGNED_CHAR, 3);
  auto* px = static_cast<unsigned char*>(image->GetScalarPointer());
  auto warm = HeatRamp(0.0, 1.0);
  for (size_t i = 0; i < mip.size(); ++i)
  {
    const double t = std::clamp((mip[i] - lo) / (hi - lo), 0.0f, 1.0f);
    double rgb[3];
    if (dark)
    {
      const double g = std::pow(t, 1.3);
      rgb[0] = 0.02 + 0.55 * g;
      rgb[1] = 0.025 + 0.50 * g;
      rgb[2] = 0.035 + 0.48 * g;
    }
    else
    {
      warm->GetColor(0.25 + 0.6 * t, rgb);
      const int x = static_cast<int>(i % w);
      const int y = static_cast<int>(i / w);
      const double ex = std::min(x, w - 1 - x) / (0.18 * w);
      const double ey = std::min(y, h - 1 - y) / (0.12 * h);
      const double fade = std::clamp(std::min(ex, ey), 0.0, 1.0);
      const double m = 1.0 - 0.58 * std::pow(t, 0.85) * fade * fade * (3.0 - 2.0 * fade);
      for (int c = 0; c < 3; ++c)
      {
        rgb[c] = m * 1.0 + (1.0 - m) * rgb[c];
      }
    }
    for (int c = 0; c < 3; ++c)
    {
      px[i * 3 + c] = static_cast<unsigned char>(std::clamp(rgb[c], 0.0, 1.0) * 255.0 + 0.5);
    }
  }

  double bounds[6];
  mr->GetBounds(bounds);
  double o[3];
  double p1[3];
  double p2[3];
  for (int c = 0; c < 3; ++c)
  {
    o[c] = bounds[2 * c];
  }
  o[axis] = planeCoord;
  std::copy(o, o + 3, p1);
  std::copy(o, o + 3, p2);
  p1[a] = bounds[2 * a + 1];
  p2[b] = bounds[2 * b + 1];
  vtkNew<vtkPlaneSource> plane;
  plane->SetOrigin(o);
  plane->SetPoint1(p1);
  plane->SetPoint2(p2);
  plane->Update();
  vtkNew<vtkTexture> texture;
  texture->SetInputData(image);
  texture->InterpolateOn();
  texture->MipmapOn();
  auto actor = MakeActor(plane->GetOutput());
  actor->SetTexture(texture);
  actor->GetProperty()->SetInterpolationToFlat();
  actor->GetProperty()->SetAmbient(1.0);
  actor->GetProperty()->SetDiffuse(0.0);
  actor->GetProperty()->SetSpecular(0.0);
  return actor;
}

struct View
{
  Vec3 Focal;
  Vec3 Dir;
  Vec3 Up;
  double Distance;
};

View ArgView(const Context& c, int argc, char* argv[], int first)
{
  double b[6];
  c.Wall->GetBounds(b);
  View v;
  v.Focal = { 0.5 * (b[0] + b[1]), 0.5 * (b[2] + b[3]), 0.5 * (b[4] + b[5]) };
  v.Dir = { -1, 0, 0 };
  v.Up = { 0, 0, 1 };
  v.Distance = 2.0 * std::max({ b[1] - b[0], b[3] - b[2], b[5] - b[4] });
  auto arg = [&](int i, double fallback) { return argc > first + i ? std::atof(argv[first + i]) : fallback; };
  v.Dir = Unit({ arg(0, v.Dir[0]), arg(1, v.Dir[1]), arg(2, v.Dir[2]) });
  v.Up = { arg(3, v.Up[0]), arg(4, v.Up[1]), arg(5, v.Up[2]) };
  v.Distance *= arg(6, 1.0);
  v.Focal = Add(v.Focal, { arg(7, 0.0), arg(8, 0.0), arg(9, 0.0) });
  return v;
}

void Place(vtkRenderer* ren, const View& v, double angle = 30.0)
{
  Look(ren, v.Focal.data(), v.Dir.data(), v.Up.data(), v.Distance, angle);
}

double BackdropCoord(const Context& c, const View& v, int axis)
{
  double b[6];
  c.Mr->GetBounds(b);
  return v.Dir[axis] > 0 ? b[2 * axis + 1] : b[2 * axis];
}

int DominantAxis(const Vec3& d)
{
  int axis = 0;
  for (int k = 1; k < 3; ++k)
  {
    if (std::abs(d[k]) > std::abs(d[axis]))
    {
      axis = k;
    }
  }
  return axis;
}

void AddWall(vtkRenderer* ren, vtkPolyData* wall, double opacity, const double rgb[3])
{
  auto actor = MakeActor(wall);
  Pbr(actor, rgb[0], rgb[1], rgb[2], 0.3);
  actor->GetProperty()->SetOpacity(opacity);
  actor->GetProperty()->SetCoatStrength(0.7);
  actor->GetProperty()->SetCoatRoughness(0.1);
  ren->AddActor(actor);
}

void AddSeedProbe(vtkRenderer* ren, const Cap& cap, double depth)
{
  const int segments = 96;
  const double inner = 0.25 * cap.Radius;
  const double outer = 1.25 * cap.Radius;
  const double half = 0.22;
  vtkNew<vtkPoints> pts;
  vtkNew<vtkCellArray> polys;
  const Vec3 base = Add(cap.Center, Mul(cap.Normal, depth));
  for (int i = 0; i <= segments; ++i)
  {
    const double a = 2.0 * vtkMath::Pi() * i / segments;
    const Vec3 dir = Add(Mul(cap.E1, std::cos(a)), Mul(cap.E2, std::sin(a)));
    for (double r : { inner, outer })
    {
      for (double s : { -half, half })
      {
        const Vec3 p = Add(Add(base, Mul(dir, r)), Mul(cap.Normal, s));
        pts->InsertNextPoint(p.data());
      }
    }
  }
  auto id = [](int i, int k) { return static_cast<vtkIdType>(i * 4 + k); };
  for (int i = 0; i < segments; ++i)
  {
    const int faces[4][2] = { { 0, 1 }, { 2, 3 }, { 0, 2 }, { 1, 3 } };
    for (const auto& f : faces)
    {
      const vtkIdType quad[4] = { id(i, f[0]), id(i + 1, f[0]), id(i + 1, f[1]), id(i, f[1]) };
      polys->InsertNextCell(4, quad);
    }
  }
  vtkNew<vtkPolyData> ring;
  ring->SetPoints(pts);
  ring->SetPolys(polys);
  vtkNew<vtkTriangleFilter> tri;
  tri->SetInputData(ring);
  vtkNew<vtkPolyDataNormals> normals;
  normals->SetInputConnection(tri->GetOutputPort());
  normals->SetFeatureAngle(60.0);
  normals->Update();
  auto actor = MakeActor(normals->GetOutput());
  Pbr(actor, 0.85, 0.87, 0.92, 0.2);
  actor->GetProperty()->SetOpacity(0.35);
  ren->AddActor(actor);

  vtkNew<vtkSphereSource> handle;
  const Vec3 hc = Add(Add(base, Mul(cap.E1, outer)), Mul(cap.Normal, half));
  handle->SetCenter(hc.data());
  handle->SetRadius(0.18);
  handle->SetThetaResolution(48);
  handle->SetPhiResolution(24);
  handle->Update();
  auto knob = MakeActor(handle->GetOutput());
  Pbr(knob, 0.20, 0.62, 0.22, 0.25);
  knob->GetProperty()->SetCoatStrength(1.0);
  knob->GetProperty()->SetCoatRoughness(0.05);
  ren->AddActor(knob);
}

void WhiteBackground(vtkRenderer* ren)
{
  ren->GradientBackgroundOff();
  ren->SetBackground(1.0, 1.0, 1.0);
}

std::vector<Path> ReleasePaths(const Flow& flow, const Cap& cap, double peak, int perRelease,
  const std::vector<double>& offsets, double duration, double fraction, unsigned seed)
{
  std::vector<Vec3> seeds;
  std::vector<double> phases;
  for (size_t r = 0; r < offsets.size(); ++r)
  {
    auto disk = DiskSeeds(cap, perRelease, fraction, 0.15, seed + static_cast<unsigned>(r));
    for (const auto& x : disk)
    {
      seeds.push_back(x);
      phases.push_back(peak + offsets[r]);
    }
  }
  auto paths = IntegrateAll(flow, seeds, phases, duration, 0.001);
  size_t points = 0;
  for (const auto& p : paths)
  {
    points += p.X.size();
  }
  std::cout << paths.size() << " pathlines, " << points << " points\n";
  return paths;
}

std::vector<Path> Decimate(const std::vector<Path>& paths, int stride)
{
  std::vector<Path> out;
  for (const auto& p : paths)
  {
    Path q;
    q.Seed = p.Seed;
    for (size_t i = 0; i < p.X.size(); i += stride)
    {
      q.X.push_back(p.X[i]);
      q.Speed.push_back(p.Speed[i]);
      q.Phase.push_back(p.Phase[i]);
    }
    if (!p.X.empty() && (p.X.size() - 1) % stride != 0)
    {
      q.X.push_back(p.X.back());
      q.Speed.push_back(p.Speed.back());
      q.Phase.push_back(p.Phase.back());
    }
    out.push_back(q);
  }
  return out;
}

void AddContext(vtkRenderer* ren, const Context& c, const View& v, double wallOpacity)
{
  const int axis = DominantAxis(v.Dir);
  ren->AddActor(MipBackdrop(c.Mr, axis, BackdropCoord(c, v, axis), false));
  const double rgb[3] = { 0.92, 0.86, 0.80 };
  AddWall(ren, c.Wall, wallOpacity, rgb);
}

void Pathlines(const Flow& flow, const Context& c, const View& v)
{
  const Cap cap = InflowCap(flow);
  const double peak = PeakPhase(flow);
  auto paths = ReleasePaths(flow, cap, peak, 52, { -0.10, -0.075, -0.05, -0.025, 0.0 }, 0.30, 0.72, 3);
  auto lines = ToPolyLines(Decimate(paths, 3), 6);
  auto lut = HeatRamp(0.0, 110.0);

  vtkNew<vtkRenderer> ren;
  WhiteBackground(ren);
  StudioLighting(ren, 1.1);
  AddContext(ren, c, v, 0.16);
  AddIllustrativeLines(ren, lines, lut, 0.055);
  AddSeedProbe(ren, cap, 0.15);
  auto win = MakeWindow(ren);
  Place(ren, v);
  Save(win, "aorta-pathlines.png");
}

void Halos(const Flow& flow, const Context& c, const View& v)
{
  const Cap cap = InflowCap(flow);
  const double peak = PeakPhase(flow);
  auto paths = ReleasePaths(flow, cap, peak, 40, { -0.08, -0.04, 0.0 }, 0.12, 0.7, 9);
  auto lines = ToPolyLines(Decimate(paths, 2), 6);
  auto lut = HeatRamp(0.0, 110.0);
  vtkNew<vtkRenderWindow> win;
  win->SetSize(Width, Height);
  win->SetMultiSamples(8);
  win->ShowWindowOff();
  win->UseOffScreenBuffersOn();
  std::vector<vtkSmartPointer<vtkRenderer>> renderers;
  for (int k = 0; k < 2; ++k)
  {
    auto ren = vtkSmartPointer<vtkRenderer>::New();
    ren->SetViewport(0.5 * k, 0.0, 0.5 * (k + 1), 1.0);
    WhiteBackground(ren);
    StudioLighting(ren, 1.1);
    AddContext(ren, c, v, 0.14);
    if (k == 0)
    {
      auto actor = MakeActor(Tubes(lines, 0.055, 12), lut, "speed");
      actor->GetProperty()->SetInterpolationToPBR();
      actor->GetProperty()->SetRoughness(0.38);
      actor->GetProperty()->SetCoatStrength(0.4);
      ren->AddActor(actor);
    }
    else
    {
      AddIllustrativeLines(ren, lines, lut, 0.055);
    }
    win->AddRenderer(ren);
    Place(ren, v);
    renderers.push_back(ren);
  }
  Save(win, "aorta-pathlines-halos.png");
}

vtkSmartPointer<vtkPolyData> PathSurface(const std::vector<Path>& ring, int stripes, double maxEdge)
{
  vtkNew<vtkPoints> points;
  vtkNew<vtkCellArray> polys;
  vtkNew<vtkFloatArray> speed;
  speed->SetName("speed");
  vtkNew<vtkFloatArray> stripe;
  stripe->SetName("stripe");
  std::vector<std::vector<vtkIdType>> ids(ring.size());
  for (size_t i = 0; i < ring.size(); ++i)
  {
    for (size_t j = 0; j < ring[i].X.size(); ++j)
    {
      ids[i].push_back(points->InsertNextPoint(ring[i].X[j].data()));
      speed->InsertNextValue(ring[i].Speed[j]);
    }
  }
  const size_t n = ring.size();
  for (size_t i = 0; i < n; ++i)
  {
    const size_t k = (i + 1) % n;
    const size_t steps = std::min(ids[i].size(), ids[k].size());
    const float band = (i * stripes * 3 / n) % 3 == 0 ? 1.0f : 0.0f;
    for (size_t j = 0; j + 1 < steps; ++j)
    {
      if (Norm(Sub(ring[i].X[j + 1], ring[k].X[j + 1])) > maxEdge)
      {
        break;
      }
      const vtkIdType a[3] = { ids[i][j], ids[k][j], ids[k][j + 1] };
      const vtkIdType b[3] = { ids[i][j], ids[k][j + 1], ids[i][j + 1] };
      polys->InsertNextCell(3, a);
      polys->InsertNextCell(3, b);
      stripe->InsertNextValue(band);
      stripe->InsertNextValue(band);
    }
  }
  vtkNew<vtkPolyData> surface;
  surface->SetPoints(points);
  surface->SetPolys(polys);
  surface->GetPointData()->AddArray(speed);
  surface->GetCellData()->AddArray(stripe);
  vtkNew<vtkPolyDataNormals> normals;
  normals->SetInputData(surface);
  normals->SplittingOff();
  normals->ConsistencyOn();
  normals->Update();
  vtkSmartPointer<vtkPolyData> out = normals->GetOutput();
  return out;
}

std::vector<Vec3> RingSeeds(const Cap& cap, int count, double fraction, double depth)
{
  std::vector<Vec3> seeds;
  for (int i = 0; i < count; ++i)
  {
    const double a = 2.0 * vtkMath::Pi() * i / count;
    seeds.push_back(Add(Add(cap.Center, Mul(cap.Normal, depth)),
      Add(Mul(cap.E1, fraction * cap.Radius * std::cos(a)), Mul(cap.E2, fraction * cap.Radius * std::sin(a)))));
  }
  return seeds;
}

void Surfaces(const Flow& flow, const Context& c, const View& v, double start, double duration)
{
  const Cap cap = InflowCap(flow);
  const double peak = PeakPhase(flow);
  vtkNew<vtkRenderer> ren;
  WhiteBackground(ren);
  StudioLighting(ren, 1.15);
  AddContext(ren, c, v, 0.12);

  struct Layer
  {
    double Fraction;
    double Opacity;
    double A[3];
    double B[3];
  };
  const Layer layers[2] = {
    { 0.32, 1.0, { 0.72, 0.10, 0.06 }, { 1.00, 0.78, 0.25 } },
    { 0.58, 0.45, { 0.80, 0.82, 0.86 }, { 0.98, 0.62, 0.12 } },
  };
  for (const auto& layer : layers)
  {
    auto seeds = RingSeeds(cap, 480, layer.Fraction, 0.15);
    std::vector<double> phases(seeds.size(), peak + start);
    auto ring = Decimate(IntegrateAll(flow, seeds, phases, duration, 0.0005), 2);
    auto surface = PathSurface(ring, 18, 0.3);
    std::cout << "path surface at " << layer.Fraction << ": " << surface->GetNumberOfCells() << " triangles\n";
    vtkNew<vtkLookupTable> lut;
    lut->SetNumberOfTableValues(2);
    lut->SetTableRange(0.0, 1.0);
    lut->SetTableValue(0, layer.A[0], layer.A[1], layer.A[2], 1.0);
    lut->SetTableValue(1, layer.B[0], layer.B[1], layer.B[2], 1.0);
    lut->Build();
    auto actor = MakeActor(surface, lut, "stripe", false);
    actor->GetMapper()->InterpolateScalarsBeforeMappingOff();
    actor->GetProperty()->SetInterpolationToPBR();
    actor->GetProperty()->SetRoughness(0.32);
    actor->GetProperty()->SetCoatStrength(0.6);
    actor->GetProperty()->SetCoatRoughness(0.08);
    actor->GetProperty()->SetOpacity(layer.Opacity);
    ren->AddActor(actor);

    auto front = RingSeeds(cap, 480, layer.Fraction, 0.15);
    std::vector<Path> edge(1);
    for (const auto& x : front)
    {
      edge[0].X.push_back(x);
      edge[0].Speed.push_back(0.0f);
      edge[0].Phase.push_back(0.0f);
    }
    edge[0].X.push_back(front.front());
    edge[0].Speed.push_back(0.0f);
    edge[0].Phase.push_back(0.0f);
    auto rim = MakeActor(Tubes(ToPolyLines(edge), 0.035, 10));
    Pbr(rim, 0.05, 0.05, 0.06, 0.4);
    ren->AddActor(rim);
  }
  AddSeedProbe(ren, cap, 0.15);
  auto win = MakeWindow(ren);
  Place(ren, v);
  Save(win, "aorta-pathsurfaces.png");
}

void Particles(const Flow& flow, const Context& c, const View& v, double snapshot)
{
  const Cap cap = InflowCap(flow);
  const double peak = PeakPhase(flow);
  const double end = peak + snapshot;
  std::vector<Vec3> seeds;
  std::vector<double> phases;
  std::vector<double> durations;
  int release = 0;
  for (double t = peak - 0.13; t < end - 0.01; t += 0.004, ++release)
  {
    auto disk = DiskSeeds(cap, 34, 0.8, 0.15, 100 + release);
    for (const auto& x : disk)
    {
      seeds.push_back(x);
      phases.push_back(t);
      durations.push_back(end - t);
    }
  }
  auto paths = IntegrateAll(flow, seeds, phases, durations, 0.001);

  vtkNew<vtkPoints> centers;
  vtkNew<vtkFloatArray> speed;
  speed->SetName("speed");
  std::vector<Path> tails;
  for (size_t i = 0; i < paths.size(); ++i)
  {
    const auto& p = paths[i];
    const size_t expected = static_cast<size_t>(durations[i] / 0.001);
    if (p.X.size() < 2 || p.X.size() + 2 < expected)
    {
      continue;
    }
    centers->InsertNextPoint(p.X.back().data());
    speed->InsertNextValue(p.Speed.back());
    Path tail;
    const size_t from = p.X.size() > 28 ? p.X.size() - 28 : 0;
    for (size_t j = from; j < p.X.size(); j += 2)
    {
      tail.X.push_back(p.X[j]);
      tail.Speed.push_back(p.Speed[j]);
      tail.Phase.push_back(p.Phase[j]);
    }
    tails.push_back(tail);
  }
  std::cout << centers->GetNumberOfPoints() << " particles at phase " << end << " s\n";
  vtkNew<vtkPolyData> cloud;
  cloud->SetPoints(centers);
  cloud->GetPointData()->AddArray(speed);
  cloud->GetPointData()->SetActiveScalars("speed");

  vtkNew<vtkSphereSource> ball;
  ball->SetRadius(0.11);
  ball->SetThetaResolution(24);
  ball->SetPhiResolution(16);
  vtkNew<vtkGlyph3DMapper> glyphs;
  glyphs->SetInputData(cloud);
  glyphs->SetSourceConnection(ball->GetOutputPort());
  glyphs->ScalingOff();
  auto lut = HeatRamp(0.0, 110.0);
  glyphs->SetLookupTable(lut);
  glyphs->UseLookupTableScalarRangeOn();
  glyphs->SetScalarModeToUsePointFieldData();
  glyphs->SelectColorArray("speed");
  glyphs->ScalarVisibilityOn();
  vtkNew<vtkActor> balls;
  balls->SetMapper(glyphs);
  balls->GetProperty()->SetInterpolationToPBR();
  balls->GetProperty()->SetRoughness(0.3);
  balls->GetProperty()->SetCoatStrength(0.8);
  balls->GetProperty()->SetCoatRoughness(0.06);

  vtkNew<vtkRenderer> ren;
  WhiteBackground(ren);
  StudioLighting(ren, 1.15);
  AddContext(ren, c, v, 0.14);
  ren->AddActor(balls);
  auto trails = MakeActor(ToPolyLines(tails, 2));
  trails->GetProperty()->SetColor(0.08, 0.06, 0.06);
  trails->GetProperty()->SetRenderLinesAsTubes(true);
  trails->GetProperty()->SetLineWidth(2.0);
  ren->AddActor(trails);
  AddSeedProbe(ren, cap, 0.15);
  auto win = MakeWindow(ren);
  Place(ren, v);
  Save(win, "aorta-particles.png");
}

void Preview(const Flow& flow, const Context& c)
{
  const Cap cap = InflowCap(flow);
  const double peak = PeakPhase(flow);
  auto seeds = DiskSeeds(cap, 150, 0.85, 0.15, 1);
  std::vector<double> phases(seeds.size(), peak - 0.06);
  auto paths = IntegrateAll(flow, seeds, phases, 0.5, 0.0012);
  auto lines = ToPolyLines(paths);
  auto lut = HeatRamp(0.0, 120.0);
  const Vec3 dirs[6] = { { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 } };
  const Vec3 ups[6] = { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 0 } };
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
    View v = ArgView(c, 0, nullptr, 0);
    v.Dir = dirs[k];
    v.Up = ups[k];
    const int axis = DominantAxis(v.Dir);
    ren->AddActor(MipBackdrop(c.Mr, axis, BackdropCoord(c, v, axis), false));
    const double rgb[3] = { 0.85, 0.85, 0.9 };
    AddWall(ren, c.Wall, 0.25, rgb);
    auto actor = MakeActor(lines, lut, "speed");
    actor->GetProperty()->SetRenderLinesAsTubes(true);
    actor->GetProperty()->SetLineWidth(2.0);
    ren->AddActor(actor);
    win->AddRenderer(ren);
    Place(ren, v);
    renderers.push_back(ren);
  }
  Save(win, "preview-aorta.png");
}
}

int main(int argc, char* argv[])
{
  if (argc < 4)
  {
    std::cerr << "usage: aorta <data dir> <out dir> <preview|pathlines|halos|surfaces|particles>"
                 " [dir xyz] [up xyz] [distance scale] [focal offset xyz]\n";
    return 1;
  }
  bf::DataRoot = argv[1];
  bf::OutDir = argv[2];
  const std::string mode = argv[3];
  vtkObjectFactory::SetPreferences("RenderingBackend=WebGPU");

  Flow flow;
  flow.Load();
  auto context = LoadContext();
  const auto view = ArgView(context, argc, argv, 4);
  if (mode == "preview")
  {
    Preview(flow, context);
  }
  else if (mode == "pathlines")
  {
    Pathlines(flow, context, view);
  }
  else if (mode == "halos")
  {
    Halos(flow, context, view);
  }
  else if (mode == "surfaces")
  {
    Surfaces(flow, context, view, argc > 14 ? std::atof(argv[14]) : -0.07,
      argc > 15 ? std::atof(argv[15]) : 0.2);
  }
  else if (mode == "particles")
  {
    Particles(flow, context, view, argc > 14 ? std::atof(argv[14]) : 0.08);
  }
  return 0;
}
