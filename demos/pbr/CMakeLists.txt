cmake_minimum_required(VERSION 3.16)
project(PBRShots CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(VTK REQUIRED COMPONENTS
  CommonCore CommonDataModel CommonMath
  FiltersCore FiltersGeneral FiltersSources FiltersTexture
  IOImage IOPLY IOXML
  ImagingCore ImagingGeneral
  RenderingCore RenderingWebGPU)

# pbrshots renders the material studies, medshots the medical datasets
foreach (target IN ITEMS pbrshots medshots)
  add_executable(${target} ${target}.cxx)
  target_link_libraries(${target} PRIVATE ${VTK_LIBRARIES})
endforeach ()
vtk_module_autoinit(TARGETS pbrshots medshots MODULES ${VTK_LIBRARIES})
