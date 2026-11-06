#ifndef BlogSceneOptions_h
#define BlogSceneOptions_h

#include <array>
#include <cstdlib>
#include <sstream>
#include <vector>

inline std::vector<double> ListOption(const char* key, std::vector<double> fallback)
{
  const char* value = std::getenv(key);
  if (!value) return fallback;
  std::string text(value);
  std::replace(text.begin(), text.end(), ',', ' ');
  std::replace(text.begin(), text.end(), ';', ' ');
  std::istringstream stream(text);
  std::vector<double> result;
  double number;
  while (stream >> number) result.push_back(number);
  if (result.empty()) throw std::runtime_error(std::string("Empty option: ") + key);
  return result;
}

inline double Option(const char* key, double fallback)
{
  const char* value = std::getenv(key);
  return value ? std::stod(value) : fallback;
}

inline std::array<double, 3> Option(const char* key, std::array<double, 3> fallback)
{
  const char* value = std::getenv(key);
  if (!value) return fallback;
  std::string text(value);
  std::replace(text.begin(), text.end(), ',', ' ');
  std::istringstream stream(text);
  if (!(stream >> fallback[0] >> fallback[1] >> fallback[2]))
    throw std::runtime_error(std::string("Invalid three-component option: ") + key);
  return fallback;
}

inline void FrameCamera(vtkCamera* camera)
{
  if (std::getenv("BLOG_FOCAL"))
  {
    const auto focal = Option("BLOG_FOCAL", std::array<double, 3>{0,0,0});
    double position[3], previous[3];
    camera->GetPosition(position);
    camera->GetFocalPoint(previous);
    for (int i = 0; i < 3; ++i) position[i] += focal[i] - previous[i];
    camera->SetPosition(position);
    camera->SetFocalPoint(focal.data());
  }
  camera->SetParallelScale(Option("BLOG_SCALE", camera->GetParallelScale()));
  camera->Zoom(Option("BLOG_ZOOM", 0.95));
}

#endif
