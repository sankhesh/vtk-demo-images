#include "vtkActor.h"
#include "vtkCamera.h"
#include "vtkFlyingEdges3D.h"
#include "vtkImageCast.h"
#include "vtkImageData.h"
#include "vtkImageGaussianSmooth.h"
#include "vtkImageInterpolator.h"
#include "vtkImageResize.h"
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
#include "vtkPolyDataConnectivityFilter.h"
#include "vtkCleanPolyData.h"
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
    if (name == "bonsai")
      s = {{256,256,256}, {35,100}, {{.27,.78,.64},{.98,.73,.42}}, {.28,.68}, {1.3,.8,2}, {0,1,0}};
    else if (name == "engine")
      s = {{256,256,128}, {60,160},
        {{.65,.45,.83},{.70,.88,.48}}, {.36,.76}, {1.4,-1.8,1.5}, {0,0,1}};
    else if (name == "boston_teapot")
      s = {{256,256,178}, {50,65}, {{.24,.72,.82},{1.0,.63,.26}}, {.16,.85}, {1.3,.6,2.0}, {0,1,0}};
    else
      throw std::runtime_error("Unknown scene");
    if (name == "boston_teapot") s.Values[1] = Option("BLOG_LOBSTER_ISO", 65);
    if (name == "engine")
    {
      s.Values = ListOption("BLOG_ENGINE_VALUES", s.Values);
      s.Alpha = ListOption("BLOG_ENGINE_ALPHA", s.Alpha);
      std::vector<double> rgb;
      for (const auto& color : s.Colors) rgb.insert(rgb.end(),color.begin(),color.end());
      rgb = ListOption("BLOG_ENGINE_RGB", rgb);
      if (s.Alpha.size() != s.Values.size() || rgb.size() != 3*s.Values.size())
        throw std::runtime_error("Engine surface settings must have matching lengths");
      s.Colors.resize(s.Values.size());
      for (size_t i=0; i<s.Values.size(); ++i)
        std::copy_n(rgb.begin()+3*i,3,s.Colors[i].begin());
    }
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
    volume->SetDimensions(s.Dims.data());
    volume->AllocateScalars(VTK_UNSIGNED_CHAR, 1);
    const size_t count = size_t(s.Dims[0]) * s.Dims[1] * s.Dims[2];
    std::ifstream input(std::filesystem::path(argv[2]) / (name + ".raw"), std::ios::binary);
    input.read(static_cast<char*>(volume->GetScalarPointer()), count);
    if (input.gcount() != static_cast<std::streamsize>(count))
      throw std::runtime_error("Unexpected data size");
    vtkNew<vtkImageCast> cast;
    cast->SetInputData(volume);
    cast->SetOutputScalarTypeToFloat();
    vtkNew<vtkImageGaussianSmooth> smooth;
    smooth->SetInputConnection(cast->GetOutputPort());
    const double sigma = 1.0;
    smooth->SetStandardDeviations(sigma,sigma,sigma);
    smooth->SetRadiusFactors(2,2,2);
    std::vector<vtkSmartPointer<vtkActor>> actors;
    vtkIdType triangles = 0;
    std::array<int,3> lobsterDims{0,0,0};
    std::array<double,3> lobsterSpacing{0,0,0};
    std::array<double,6> lobsterBounds{0,0,0,0,0,0};
    for (size_t i = 0; i < s.Values.size(); ++i)
    {
      vtkNew<vtkFlyingEdges3D> contour;
      const double actorSigma = name == "boston_teapot" && i == 1 ? Option("BLOG_LOBSTER_SIGMA", .65) : sigma;
      smooth->SetStandardDeviations(actorSigma,actorSigma,actorSigma);
      contour->SetInputConnection(smooth->GetOutputPort());
      vtkNew<vtkImageResize> resize;
      vtkNew<vtkImageInterpolator> interpolator;
      if (name == "boston_teapot" && i == 1)
      {
        const double factor = Option("BLOG_LOBSTER_RESAMPLE", 2);
        if (factor < 1) throw std::runtime_error("Lobster resampling factor must be at least one");
        resize->SetInputConnection(smooth->GetOutputPort());
        interpolator->SetInterpolationModeToCubic();
        resize->SetInterpolator(interpolator);
        resize->SetResizeMethodToMagnificationFactors();
        resize->SetMagnificationFactors(factor,factor,factor);
        resize->BorderOff();
        resize->Update();
        resize->GetOutput()->GetDimensions(lobsterDims.data());
        resize->GetOutput()->GetSpacing(lobsterSpacing.data());
        resize->GetOutput()->GetBounds(lobsterBounds.data());
        double inputBounds[6]; volume->GetBounds(inputBounds);
        for (int j=0; j<6; ++j)
          if (std::abs(lobsterBounds[j]-inputBounds[j])>1e-8)
            throw std::runtime_error("Lobster interpolation changed the physical bounds");
        std::cout << "RESAMPLE dimensions=" << lobsterDims[0] << "," << lobsterDims[1]
                  << "," << lobsterDims[2] << " spacing=" << lobsterSpacing[0] << ","
                  << lobsterSpacing[1] << "," << lobsterSpacing[2] << std::endl;
        contour->SetInputConnection(resize->GetOutputPort());
      }
      contour->SetValue(0, s.Values[i]);
      contour->ComputeNormalsOff();
      vtkNew<vtkPolyDataNormals> normals;
      vtkNew<vtkPolyDataConnectivityFilter> connectivity;
      vtkNew<vtkCleanPolyData> clean;
      if (name == "boston_teapot")
      {
        connectivity->SetInputConnection(contour->GetOutputPort());
        if (i == 0) connectivity->SetExtractionModeToLargestRegion();
        else { connectivity->SetExtractionModeToClosestPointRegion(); connectivity->SetClosestPoint(139,140,88); }
        clean->SetInputConnection(connectivity->GetOutputPort());
        normals->SetInputConnection(clean->GetOutputPort());
      }
      else normals->SetInputConnection(contour->GetOutputPort());
      normals->SplittingOff();
      normals->ConsistencyOn();
      normals->Update();
      std::cout << "SURFACE iso=" << s.Values[i] << " triangles="
                << normals->GetOutput()->GetNumberOfCells() << std::endl;
      vtkSmartPointer<vtkPolyDataMapper> mapper;
      if (webgpu) mapper = vtkSmartPointer<vtkWebGPUPolyDataMapper>::New();
      else mapper = vtkSmartPointer<vtkOpenGLPolyDataMapper>::New();
      mapper->SetInputData(normals->GetOutput());
      mapper->ScalarVisibilityOff();
      vtkSmartPointer<vtkActor> actor;
      if (webgpu) actor = vtkSmartPointer<vtkWebGPUActor>::New();
      else actor = vtkSmartPointer<vtkActor>::New();
      actor->SetMapper(mapper);
      if (name == "boston_teapot" && i == 0 && Option("BLOG_MODEL_ONLY", 0)) actor->VisibilityOff();
      actor->GetProperty()->SetColor(s.Colors[i].data());
      actor->GetProperty()->SetOpacity(s.Alpha[i]);
      actor->GetProperty()->SetInterpolationToPhong();
      actor->GetProperty()->SetAmbient(flat ? 1.0 : .18);
      actor->GetProperty()->SetDiffuse(flat ? 0.0 : .82);
      actor->GetProperty()->SetSpecular(flat ? 0.0 : .25);
      actor->GetProperty()->SetSpecularPower(35);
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
      // Initialize attachments with geometry in view, before any empty tiles.
      for (int i=0; i<3; ++i)
      {
        window->Render();
        window->WaitForCompletion();
      }
      if (deep->GetWidth() != tw || deep->GetHeight() != th)
        throw std::runtime_error("Deep framebuffer dimensions do not match the capture tile");
    }
    vtkNew<vtkImageData> result;
    result->SetDimensions(width, height, 1);
    result->AllocateScalars(VTK_UNSIGNED_CHAR, 3);
    unsigned capacity = 0;
    bool peeled = false;
    std::uint32_t maxFragments=0,maxLayers=0;
    std::uint64_t pixelsOver16=0;
    unsigned overflowTiles=0;
    for (int ty = 0; ty < tiles; ++ty)
    {
      for (int tx = 0; tx < tiles; ++tx)
      {
        camera->SetWindowCenter(2.0*tx + 1 - tiles, 2.0*ty + 1 - tiles);
        if (mode == "deep")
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
        if (mode == "deep" && std::getenv("BLOG_DEEP_STATISTICS"))
        {
          auto* deep = vtkWebGPURenderer::SafeDownCast(renderer)->GetDeepFramebuffer();
          auto stats = DeepStatistics(config,deep);
          maxFragments=std::max(maxFragments,stats[0]); maxLayers=std::max(maxLayers,stats[1]);
          pixelsOver16+=stats[2]; overflowTiles+=stats[0]>capacity;
          std::cout << "STATISTICS " << tx << ',' << ty << " fragments=" << stats[0]
                    << " capacity=" << capacity << " max_layers=" << stats[1]
                    << " pixels_over_16=" << stats[2] << std::endl;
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
         << "  \"statistics_enabled\": " << (std::getenv("BLOG_DEEP_STATISTICS") ? "true" : "false") << ",\n"
         << "  \"maximum_fragments_per_tile\": " << maxFragments << ",\n"
         << "  \"maximum_recorded_layers\": " << maxLayers << ",\n"
         << "  \"pixels_over_16_samples\": " << pixelsOver16 << ",\n"
         << "  \"overflow_tiles\": " << overflowTiles << ",\n"
         << "  \"isovalues\": [";
    for (size_t i = 0; i < s.Values.size(); ++i) meta << (i ? "," : "") << s.Values[i];
    meta << "],\n  \"opacities\": [";
    for (size_t i = 0; i < s.Alpha.size(); ++i) meta << (i ? "," : "") << s.Alpha[i];
    meta << "],\n  \"rgb\": [";
    for (size_t i = 0; i < s.Colors.size(); ++i)
      meta << (i ? "," : "") << '[' << s.Colors[i][0] << ',' << s.Colors[i][1] << ',' << s.Colors[i][2] << ']';
    meta << "],\n  \"lobster_sigma\": " << Option("BLOG_LOBSTER_SIGMA", .65) << ",\n"
         << "  \"lobster_resample_factor\": " << Option("BLOG_LOBSTER_RESAMPLE", 2) << ",\n"
         << "  \"input_dimensions\": [" << s.Dims[0] << ',' << s.Dims[1] << ',' << s.Dims[2] << "],\n"
         << "  \"lobster_contour_dimensions\": [" << lobsterDims[0] << ',' << lobsterDims[1] << ',' << lobsterDims[2] << "],\n"
         << "  \"lobster_contour_spacing\": [" << lobsterSpacing[0] << ',' << lobsterSpacing[1] << ',' << lobsterSpacing[2] << "],\n"
         << "  \"lobster_contour_bounds\": [" << lobsterBounds[0] << ',' << lobsterBounds[1] << ',' << lobsterBounds[2] << ',' << lobsterBounds[3] << ',' << lobsterBounds[4] << ',' << lobsterBounds[5] << "],\n"
         << "  \"depth_peeling_used\": " << (peeled ? "true" : "false") << "\n}\n";
    window->Finalize();
  }
  catch (const std::exception& e)
  {
    std::cerr << e.what() << std::endl;
    return 1;
  }
}
