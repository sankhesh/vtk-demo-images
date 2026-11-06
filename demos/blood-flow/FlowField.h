#pragma once

#include "vtkDataArray.h"
#include "vtkFloatArray.h"
#include "vtkImageData.h"
#include "vtkPointData.h"
#include "vtkSmartPointer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace bf
{
using Vec3 = std::array<double, 3>;

inline Vec3 Add(const Vec3& a, const Vec3& b)
{
  return { a[0] + b[0], a[1] + b[1], a[2] + b[2] };
}
inline Vec3 Sub(const Vec3& a, const Vec3& b)
{
  return { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
}
inline Vec3 Mul(const Vec3& a, double s)
{
  return { a[0] * s, a[1] * s, a[2] * s };
}
inline double Dot(const Vec3& a, const Vec3& b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline Vec3 Cross(const Vec3& a, const Vec3& b)
{
  return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
}
inline double Norm(const Vec3& a)
{
  return std::sqrt(Dot(a, a));
}
inline Vec3 Unit(const Vec3& a)
{
  const double n = Norm(a);
  return n > 0.0 ? Mul(a, 1.0 / n) : a;
}

class Grid
{
public:
  Grid() = default;

  explicit Grid(vtkImageData* image)
  {
    image->GetDimensions(this->Dims.data());
    image->GetOrigin(this->Origin.data());
    image->GetSpacing(this->Spacing.data());
  }

  template <int N>
  bool Sample(const std::vector<float>& field, const Vec3& p, double* out) const
  {
    double f[3];
    int i[3];
    for (int k = 0; k < 3; ++k)
    {
      const double x = (p[k] - this->Origin[k]) / this->Spacing[k];
      if (x < 0.0 || x > this->Dims[k] - 1)
      {
        return false;
      }
      i[k] = std::min(static_cast<int>(x), this->Dims[k] - 2);
      f[k] = x - i[k];
    }
    for (int c = 0; c < N; ++c)
    {
      out[c] = 0.0;
    }
    const long sx = 1;
    const long sy = this->Dims[0];
    const long sz = static_cast<long>(this->Dims[0]) * this->Dims[1];
    const long base = i[0] * sx + i[1] * sy + i[2] * sz;
    for (int corner = 0; corner < 8; ++corner)
    {
      const int dx = corner & 1;
      const int dy = (corner >> 1) & 1;
      const int dz = (corner >> 2) & 1;
      const double w =
        (dx ? f[0] : 1.0 - f[0]) * (dy ? f[1] : 1.0 - f[1]) * (dz ? f[2] : 1.0 - f[2]);
      const long id = base + dx * sx + dy * sy + dz * sz;
      for (int c = 0; c < N; ++c)
      {
        out[c] += w * field[id * N + c];
      }
    }
    return true;
  }

  std::array<int, 3> Dims{};
  Vec3 Origin{};
  Vec3 Spacing{};
};

inline std::vector<float> ToVector(vtkDataArray* array)
{
  const vtkIdType n = array->GetNumberOfTuples() * array->GetNumberOfComponents();
  std::vector<float> out(static_cast<size_t>(n));
  for (vtkIdType i = 0; i < n; ++i)
  {
    out[static_cast<size_t>(i)] = static_cast<float>(
      array->GetComponent(i / array->GetNumberOfComponents(), i % array->GetNumberOfComponents()));
  }
  return out;
}
}
