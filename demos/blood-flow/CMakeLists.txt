cmake_minimum_required(VERSION 3.16)
project(BloodFlowShots CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if (NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif ()

find_package(VTK REQUIRED COMPONENTS
  CommonCore CommonDataModel CommonMath CommonTransforms
  FiltersCore FiltersFlowPaths FiltersGeneral FiltersGeometry FiltersModeling
  FiltersSources FiltersTexture
  IOImage IOPLY IOXML
  ImagingCore ImagingGeneral
  RenderingCore RenderingWebGPU)

set(targets aneurysm prepare_aorta)
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/aorta.cxx")
  list(APPEND targets aorta)
endif ()
foreach (target IN LISTS targets)
  add_executable(${target} ${target}.cxx)
  target_link_libraries(${target} PRIVATE ${VTK_LIBRARIES})
endforeach ()
vtk_module_autoinit(TARGETS ${targets} MODULES ${VTK_LIBRARIES})
