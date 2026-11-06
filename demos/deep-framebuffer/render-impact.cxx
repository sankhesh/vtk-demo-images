#include "vtkActor.h"
#include "vtkCamera.h"
#include "vtkFlyingEdges3D.h"
#include "vtkImageData.h"
#include "vtkXMLImageDataReader.h"
#include "vtkFieldData.h"
#include "vtkImageShrink3D.h"
#include "vtkLight.h"
#include "vtkNew.h"
#include "vtkObjectFactory.h"
#include "vtkOpenGLPolyDataMapper.h"
#include "vtkOpenGLRenderer.h"
#include "vtkPNGWriter.h"
#include "vtkPointData.h"
#include "vtkPolyData.h"
#include "vtkPolyDataNormals.h"
#include "vtkProperty.h"
#include "vtkRenderWindow.h"
#include "vtkRenderer.h"
#include "vtkVersion.h"
#include "vtkWebGPUConfiguration.h"
#include "vtkWebGPUActor.h"
#include "vtkWebGPUDeepFramebuffer.h"
#include "vtkWebGPUPolyDataMapper.h"
#include "vtkWebGPURenderer.h"
#include "vtkWebGPURenderWindow.h"
#include "vtkWindowToImageFilter.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <iomanip>
#include "options.h"
#include "deep-statistics.h"
#include "runtime.h"

struct Scene
{
  std::array<int, 3> Dims;
  std::vector<double> Values;
  std::vector<std::array<double, 3>> Colors;
  std::vector<double> Alpha;
  std::array<double, 3> Eye, Up;
};

int main(int argc, char** argv)
{
  try
  {
    if (argc < 6)
      throw std::runtime_error("Usage: render-scenes SCENE DATA_DIR OUTPUT MODE WIDTH [TILES=1] [SAMPLES=1] [REVERSE=0] [FLAT=0] [POOL_LAYERS=32]");
    const std::string name = argv[1], mode = argv[4];
    Scene s;
    if (name == "impact")
      s = {{300,300,300}, {.5,.09,.1}, {{.38,.8,.94},{1.0,.8,.35},{.88,.32,.15}}, {.38,.24,.55}, {1.4,.65,2.0}, {0,1,0}};
    else
      throw std::runtime_error("Unknown scene");
    const auto values = Option("BLOG_IMPACT_VALUES", std::array<double,3>{.5,.09,.1});
    s.Values.assign(values.begin(), values.end());
    if (mode != "deep" && mode != "blend" && mode != "weighted" && mode != "peel")
      throw std::runtime_error("Unknown mode");
    s.Eye = Option("BLOG_EYE", s.Eye);
    const int width = std::stoi(argv[5]), height = width * 4 / 5;
    const int tiles = argc > 6 ? std::stoi(argv[6]) : 1;
    const int samples = argc > 7 ? std::stoi(argv[7]) : 1;
    const bool reverse = argc > 8 && std::stoi(argv[8]), flat = argc > 9 && std::stoi(argv[9]);
    const int poolLayers = argc > 10 ? std::stoi(argv[10]) : 32;
    if (width <= 0 || tiles <= 0 || samples <= 0 || width % (5 * tiles))
      throw std::runtime_error("Width must be positive and divisible by 5 * tiles");
    const int tw = width / tiles * samples, th = height / tiles * samples;
    const bool webgpu = mode == "deep" || mode == "blend";
    vtkObjectFactory::SetPreferences(webgpu ? "RenderingBackend=WebGPU" : "RenderingBackend=OpenGL");
    vtkSmartPointer<vtkRenderWindow> window;
    vtkSmartPointer<vtkRenderer> renderer;
    vtkNew<vtkWebGPUConfiguration> config;
    if (webgpu)
    {
      config->SetBackend(vtkWebGPUConfiguration::BackendType::Metal);
      if (!config->Initialize()) throw std::runtime_error("No Metal WebGPU adapter");
      auto rw = vtkSmartPointer<vtkWebGPURenderWindow>::New();
      rw->SetWGPUConfiguration(config);
      window = rw;
      auto ren = vtkSmartPointer<vtkWebGPURenderer>::New();
      ren->UseRenderBundlesOff();
      ren->SetUseDeepFramebufferTransparency(mode == "deep");
      renderer = ren;
    }
    else
    {
      window = vtkSmartPointer<vtkRenderWindow>::New();
      renderer = vtkSmartPointer<vtkOpenGLRenderer>::New();
      renderer->SetUseOIT(mode == "weighted");
      renderer->SetUseDepthPeeling(mode == "peel");
      renderer->SetMaximumNumberOfPeels(64);
      renderer->SetOcclusionRatio(0);
      renderer->UseFXAAOff();
    }
    std::cout << "DAWN_RUNTIME " << DawnRuntimePath() << std::endl;
    window->SetShowWindow(false);
    window->SetUseOffScreenBuffers(true);
    window->SetMultiSamples(0);
    window->SetAlphaBitPlanes(1);
    window->SetSize(tw, th);
    window->AddRenderer(renderer);
    renderer->SetBackground(.055,.075,.105);
    renderer->AutomaticLightCreationOff();
    for (int i = 0; i < 3; ++i)
    {
      vtkNew<vtkLight> light;
      light->SetLightTypeToCameraLight();
      if (i == 0) { light->SetPosition(-.6,.8,1); light->SetIntensity(.85); }
      if (i == 1) { light->SetPosition(.8,.1,.6); light->SetIntensity(.45); }
      if (i == 2) { light->SetPosition(.2,-.6,-1); light->SetIntensity(.3); }
      light->SetFocalPoint(0,0,0);
      renderer->AddLight(light);
    }

    vtkNew<vtkImageData> volume;
    vtkNew<vtkXMLImageDataReader> reader;
    reader->SetFileName(argv[2]); reader->Update();
    volume->ShallowCopy(reader->GetOutput());
    if (volume->GetNumberOfPoints() == 0 || !volume->GetFieldData()->GetArray("simulated_time")) throw std::runtime_error("Invalid simulation input");
    std::cout << "TIME " << volume->GetFieldData()->GetArray("simulated_time")->GetTuple1(0) << std::endl;
    double bounds[6]; volume->GetBounds(bounds);
    std::cout << "BOUNDS " << bounds[0]<<","<<bounds[1]<<" "<<bounds[2]<<","<<bounds[3]<<" "<<bounds[4]<<","<<bounds[5]<<std::endl;
    std::vector<vtkSmartPointer<vtkActor>> actors;
    vtkIdType triangles = 0;
    for (int i = 0; i < static_cast<int>(s.Values.size()); ++i)
    {
      const char* fields[] = {"v02", "tev", "v03"};
      volume->GetPointData()->SetActiveScalars(fields[i]);
      if (!volume->GetPointData()->GetArray(fields[i])) throw std::runtime_error("Missing scalar field");
      volume->Modified();
      vtkNew<vtkFlyingEdges3D> contour;
      contour->SetInputData(volume);
      contour->SetValue(0, s.Values[i]);
      contour->ComputeNormalsOff();
      vtkNew<vtkPolyDataNormals> normals;
      normals->SetInputConnection(contour->GetOutputPort());
      normals->SplittingOff();
      normals->ConsistencyOn();
      normals->Update();
      vtkSmartPointer<vtkPolyDataMapper> mapper;
      if (webgpu) mapper = vtkSmartPointer<vtkWebGPUPolyDataMapper>::New();
      else mapper = vtkSmartPointer<vtkOpenGLPolyDataMapper>::New();
      mapper->SetInputData(normals->GetOutput());
      mapper->ScalarVisibilityOff();
      vtkSmartPointer<vtkActor> actor;
      if (webgpu) actor = vtkSmartPointer<vtkWebGPUActor>::New();
      else actor = vtkSmartPointer<vtkActor>::New();
      actor->SetMapper(mapper);
      actor->GetProperty()->SetColor(s.Colors[i].data());
      actor->GetProperty()->SetOpacity(s.Alpha[i]);
      actor->GetProperty()->SetInterpolationToPhong();
      actor->GetProperty()->SetAmbient(flat ? 1.0 : .18);
      actor->GetProperty()->SetDiffuse(flat ? 0.0 : .82);
      actor->GetProperty()->SetSpecular(flat ? 0.0 : .25);
      actor->GetProperty()->SetSpecularPower(35);
      double surfaceBounds[6]; normals->GetOutput()->GetBounds(surfaceBounds);
      std::cout << "SURFACE " << fields[i] << " iso=" << s.Values[i] << " cells=" << normals->GetOutput()->GetNumberOfCells() << " bounds=";
      for (double value : surfaceBounds) std::cout << value << ",";
      std::cout << std::endl;
      triangles += normals->GetOutput()->GetNumberOfCells();
      actors.push_back(actor);
    }
    if (reverse) std::reverse(actors.begin(), actors.end());
    for (const auto& actor : actors) renderer->AddActor(actor);
    auto* camera = renderer->GetActiveCamera();
    camera->SetPosition(s.Eye.data());
    camera->SetFocalPoint(0,0,0);
    camera->SetViewUp(s.Up.data());
    camera->ParallelProjectionOn();
    renderer->ResetCamera();
    FrameCamera(camera);
    renderer->ResetCameraClippingRange();
    const double fullScale = camera->GetParallelScale();
    camera->SetParallelScale(fullScale / tiles);
    if (mode == "deep")
    {
      window->SetSize(1,1);
      window->Render();
      auto* deep = vtkWebGPURenderer::SafeDownCast(renderer)->GetDeepFramebuffer();
      if (!deep) throw std::runtime_error("Deep framebuffer was not allocated");
      deep->SetAverageLayersPerPixel(poolLayers);
      window->SetSize(tw,th);
      camera->SetWindowCenter(0,0);
      for (int i=0; i<3; ++i)
      {
        window->Render();
        window->WaitForCompletion();
      }
      if (deep->GetWidth()!=tw || deep->GetHeight()!=th)
        throw std::runtime_error("Deep framebuffer dimensions do not match the capture tile");
    }
    vtkNew<vtkImageData> result;
    result->SetDimensions(width, height, 1);
    result->AllocateScalars(VTK_UNSIGNED_CHAR, 3);
    unsigned capacity = 0;
    bool peeled = false;
    std::uint32_t maxFragments=0,maxLayers=0;
    std::uint64_t pixelsOver16=0;
    unsigned overflowTiles=0,peelingTiles=0;
    for (int ty = 0; ty < tiles; ++ty)
    {
      for (int tx = 0; tx < tiles; ++tx)
      {
        camera->SetWindowCenter(2.0*tx + 1 - tiles, 2.0*ty + 1 - tiles);
        if (mode=="deep")
          vtkWebGPURenderer::SafeDownCast(renderer)->GetDeepFramebuffer()->Clear();
        window->Render();
        window->Render();
        window->WaitForCompletion();
        vtkNew<vtkWindowToImageFilter> capture;
        capture->SetInput(window);
        capture->ReadFrontBufferOff();
        capture->SetInputBufferTypeToRGB();
        capture->ShouldRerenderOff();
        capture->Update();
        vtkNew<vtkImageShrink3D> shrink;
        shrink->SetInputConnection(capture->GetOutputPort());
        shrink->SetShrinkFactors(samples,samples,1);
        shrink->AveragingOn();
        shrink->Update();
        auto* tile = shrink->GetOutput();
        for (int y = 0; y < height/tiles; ++y)
          for (int x = 0; x < width/tiles; ++x)
            std::copy_n(static_cast<unsigned char*>(tile->GetScalarPointer(x,y,0)), 3,
              static_cast<unsigned char*>(result->GetScalarPointer(tx*width/tiles+x,ty*height/tiles+y,0)));
        if (auto* wg = vtkWebGPURenderer::SafeDownCast(renderer))
          if (auto* deep = wg->GetDeepFramebuffer()) capacity = deep->GetFragmentNodeCapacity();
        peeled = renderer->GetLastRenderingUsedDepthPeeling();
        peelingTiles += peeled;
        if (mode=="deep")
        {
          auto* deep=vtkWebGPURenderer::SafeDownCast(renderer)->GetDeepFramebuffer();
          auto stats=DeepStatistics(config,deep);
          maxFragments=std::max(maxFragments,stats[0]);
          maxLayers=std::max(maxLayers,stats[1]);
          pixelsOver16+=stats[2]; overflowTiles+=stats[0]>capacity;
          std::cout << "STATISTICS " << tx << ',' << ty << " fragments=" << stats[0]
                    << " capacity=" << capacity << " max_layers=" << stats[1] << std::endl;
        }
        std::cout << name << ' ' << mode << " tile " << tx << ',' << ty << " capacity=" << capacity << std::endl;
      }
    }
    vtkNew<vtkPNGWriter> writer;
    writer->SetFileName(argv[3]);
    writer->SetInputData(result);
    writer->Write();
    if (mode == "peel" && !peeled) throw std::runtime_error("Depth peeling was requested but not used");
    std::ofstream meta(std::string(argv[3]) + ".json");
    meta << std::setprecision(15) << "{\n  \"vtk_version\": \"" << vtkVersion::GetVTKVersion() << "\",\n"
         << "  \"scene\": \"" << name << "\",\n  \"mode\": \"" << mode << "\",\n"
         << "  \"backend\": \"" << (webgpu ? config->GetBackendInUseAsString() : "OpenGL") << "\",\n"
         << "  \"dawn_runtime_library\": \"" << DawnRuntimePath() << "\",\n"
         << "  \"maximum_fragments_per_tile\": " << maxFragments << ",\n"
         << "  \"maximum_recorded_layers\": " << maxLayers << ",\n"
         << "  \"pixels_over_16_samples\": " << pixelsOver16 << ",\n"
         << "  \"overflow_tiles\": " << overflowTiles << ",\n"
         << "  \"peeling_tiles\": " << peelingTiles << ",\n"
         << "  \"maximum_peeling_iterations\": 64, \"occlusion_ratio\": 0,\n"
         << "  \"opacities\": [" << s.Alpha[0] << ',' << s.Alpha[1] << ',' << s.Alpha[2] << "],\n"
         << "  \"rgb\": [";
    for (size_t i=0;i<s.Colors.size();++i)
      meta << (i ? "," : "") << '[' << s.Colors[i][0] << ',' << s.Colors[i][1] << ',' << s.Colors[i][2] << ']';
    meta << "],\n"
         << "  \"width\": " << width << ", \"height\": " << height << ",\n"
         << "  \"tiles_per_axis\": " << tiles << ", \"samples_per_axis\": " << samples << ",\n"
         << "  \"tile_width\": " << tw << ", \"tile_height\": " << th << ",\n"
         << "  \"node_capacity_per_tile\": " << capacity << ", \"average_layers_requested\": " << poolLayers << ",\n"
         << "  \"resolve_layers\": 16, \"triangles\": " << triangles << ",\n"
         << "  \"actor_order_reversed\": " << (reverse ? "true" : "false") << ",\n"
         << "  \"flat\": " << (flat ? "true" : "false") << ",\n"
         << "  \"eye_direction\": [" << s.Eye[0] << ',' << s.Eye[1] << ',' << s.Eye[2] << "],\n"
         << "  \"camera_position\": [" << camera->GetPosition()[0] << ',' << camera->GetPosition()[1] << ',' << camera->GetPosition()[2] << "],\n"
         << "  \"focal_point\": [" << camera->GetFocalPoint()[0] << ',' << camera->GetFocalPoint()[1] << ',' << camera->GetFocalPoint()[2] << "],\n"
         << "  \"parallel_scale\": " << fullScale << ",\n"
         << "  \"simulated_time_s\": " << volume->GetFieldData()->GetArray("simulated_time")->GetTuple1(0) << ",\n"
         << "  \"isovalues\": [" << s.Values[0] << ',' << s.Values[1] << ',' << s.Values[2] << "],\n"
         << "  \"depth_peeling_used\": " << (peeled ? "true" : "false") << "\n}\n";
    window->Finalize();
  }
  catch (const std::exception& e)
  {
    std::cerr << e.what() << std::endl;
    return 1;
  }
}
