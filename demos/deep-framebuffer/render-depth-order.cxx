#include "vtkActor.h"
#include "vtkCamera.h"
#include "vtkImageData.h"
#include "vtkNew.h"
#include "vtkObjectFactory.h"
#include "vtkOpenGLPolyDataMapper.h"
#include "vtkOpenGLRenderer.h"
#include "vtkPlaneSource.h"
#include "vtkPNGWriter.h"
#include "vtkPolyDataMapper.h"
#include "vtkProperty.h"
#include "vtkRenderWindow.h"
#include "vtkWebGPUActor.h"
#include "vtkWebGPUConfiguration.h"
#include "vtkWebGPUPolyDataMapper.h"
#include "vtkWebGPURenderer.h"
#include "vtkWebGPURenderWindow.h"
#include "vtkWindowToImageFilter.h"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

int main(int argc, char** argv)
{
  try
  {
    if (argc != 4)
      throw std::runtime_error("Usage: render-depth-order MODE RED_IN_FRONT OUTPUT_PNG");
    const std::string mode = argv[1];
    if (mode != "deep" && mode != "weighted" && mode != "peel")
      throw std::runtime_error("Unknown mode");
    const bool redFront = std::stoi(argv[2]) != 0;
    const bool webgpu = mode == "deep";
    vtkObjectFactory::SetPreferences(
      webgpu ? "RenderingBackend=WebGPU" : "RenderingBackend=OpenGL");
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
      ren->UseDeepFramebufferTransparencyOn();
      renderer = ren;
    }
    else
    {
      window = vtkSmartPointer<vtkRenderWindow>::New();
      auto ren = vtkSmartPointer<vtkOpenGLRenderer>::New();
      ren->SetUseOIT(mode == "weighted");
      ren->SetUseDepthPeeling(mode == "peel");
      ren->SetMaximumNumberOfPeels(64);
      ren->SetOcclusionRatio(0);
      ren->UseFXAAOff();
      renderer = ren;
    }
    window->SetShowWindow(false);
    window->SetUseOffScreenBuffers(true);
    window->SetMultiSamples(0);
    window->SetAlphaBitPlanes(1);
    window->SetSize(600,400);
    window->AddRenderer(renderer);
    renderer->SetBackground(0,0,0);
    for (int i = 0; i < 2; ++i)
    {
      const bool red = i == 0;
      const double z = red == redFront ? 0.1 : 0.0;
      const double x = red ? -1.1 : -0.4;
      vtkNew<vtkPlaneSource> plane;
      plane->SetOrigin(x,-0.7,z);
      plane->SetPoint1(x+1.5,-0.7,z);
      plane->SetPoint2(x,0.7,z);
      vtkSmartPointer<vtkPolyDataMapper> mapper;
      if (webgpu) mapper = vtkSmartPointer<vtkWebGPUPolyDataMapper>::New();
      else mapper = vtkSmartPointer<vtkOpenGLPolyDataMapper>::New();
      mapper->SetInputConnection(plane->GetOutputPort());
      mapper->ScalarVisibilityOff();
      vtkSmartPointer<vtkActor> actor;
      if (webgpu) actor = vtkSmartPointer<vtkWebGPUActor>::New();
      else actor = vtkSmartPointer<vtkActor>::New();
      actor->SetMapper(mapper);
      actor->GetProperty()->SetColor(red ? 1 : 0,0,red ? 0 : 1);
      actor->GetProperty()->SetOpacity(0.5);
      actor->GetProperty()->LightingOff();
      renderer->AddActor(actor);
    }
    auto* camera = renderer->GetActiveCamera();
    camera->SetPosition(0,0,5);
    camera->SetFocalPoint(0,0,0);
    camera->SetViewUp(0,1,0);
    camera->ParallelProjectionOn();
    camera->SetParallelScale(1.0);
    renderer->ResetCameraClippingRange();
    window->Render();
    window->Render();
    window->WaitForCompletion();
    const bool peeled = renderer->GetLastRenderingUsedDepthPeeling();
    if (mode == "peel" && !peeled)
      throw std::runtime_error("Depth peeling was requested but not used");
    vtkNew<vtkWindowToImageFilter> capture;
    capture->SetInput(window);
    capture->ReadFrontBufferOff();
    capture->SetInputBufferTypeToRGB();
    capture->ShouldRerenderOff();
    capture->Update();
    auto* pixel = static_cast<unsigned char*>(capture->GetOutput()->GetScalarPointer(300,200,0));
    std::ofstream meta(std::string(argv[3])+".json");
    meta << "{\"mode\":\"" << mode << "\",\"red_in_front\":" << (redFront ? "true" : "false")
         << ",\"overlap_rgb\":[" << int(pixel[0]) << ',' << int(pixel[1]) << ',' << int(pixel[2])
         << "],\"opacity\":0.5,\"lighting\":false,\"width\":600,\"height\":400,"
         << "\"depth_peeling_used\":" << (peeled ? "true" : "false") << "}\n";
    if (!meta) throw std::runtime_error("Cannot write metadata");
    vtkNew<vtkPNGWriter> writer;
    writer->SetFileName(argv[3]);
    writer->SetInputConnection(capture->GetOutputPort());
    writer->Write();
    window->Finalize();
  }
  catch (const std::exception& error)
  {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
