cmake_minimum_required(VERSION 3.20)
project(DeepFramebufferRenders LANGUAGES CXX)
find_package(VTK 9.7 REQUIRED COMPONENTS
  CommonCore CommonDataModel FiltersCore FiltersSources ImagingCore ImagingGeneral
  IOImage IOXML RenderingCore RenderingOpenGL2 RenderingWebGPU)
find_package(Dawn REQUIRED CONFIG)

foreach (target IN ITEMS render-scenes render-impact render-depth-order)
  add_executable(${target} ${target}.cxx)
  target_compile_features(${target} PRIVATE cxx_std_17)
  target_link_libraries(${target} PRIVATE ${VTK_LIBRARIES})
endforeach ()
target_link_libraries(render-scenes PRIVATE dawn::webgpu_dawn)
target_link_libraries(render-impact PRIVATE dawn::webgpu_dawn)
vtk_module_autoinit(TARGETS render-scenes render-impact render-depth-order
  MODULES VTK::RenderingOpenGL2 VTK::RenderingWebGPU)
