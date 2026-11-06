#ifndef BlogRuntime_h
#define BlogRuntime_h

#include <mach-o/dyld.h>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>

inline std::string DawnRuntimePath()
{
  std::string found;
  for (std::uint32_t i=0; i<_dyld_image_count(); ++i)
  {
    const std::filesystem::path path(_dyld_get_image_name(i));
    if (path.filename() != "libwebgpu_dawn.dylib") continue;
    const auto resolved = std::filesystem::canonical(path).string();
    if (!found.empty() && found != resolved)
      throw std::runtime_error("Multiple Dawn runtimes are loaded");
    found = resolved;
  }
  const char* expected = std::getenv("VTK_WEBGPU_LIBRARY");
  if (found.empty() || !expected || found != std::filesystem::canonical(expected).string())
    throw std::runtime_error("The loaded Dawn runtime does not match VTK_WEBGPU_LIBRARY");
  return found;
}

#endif
