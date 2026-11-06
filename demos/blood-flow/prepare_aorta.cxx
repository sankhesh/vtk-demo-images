#include "vtkDataArray.h"
#include "vtkNew.h"
#include "vtkPointData.h"
#include "vtkUnstructuredGrid.h"
#include "vtkXMLUnstructuredGridReader.h"
#include "vtkXMLUnstructuredGridWriter.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char* argv[])
{
  if (argc < 3)
  {
    std::cerr << "usage: prepare_aorta <results .vtu> <output dir>\n";
    return 1;
  }
  const std::string outDir = argv[2];

  vtkNew<vtkXMLUnstructuredGridReader> reader;
  reader->SetFileName(argv[1]);
  reader->UpdateInformation();
  std::vector<std::pair<int, std::string>> steps;
  for (int i = 0; i < reader->GetNumberOfPointArrays(); ++i)
  {
    const std::string name = reader->GetPointArrayName(i);
    const bool velocity = name.rfind("velocity_", 0) == 0;
    reader->SetPointArrayStatus(name.c_str(), velocity ? 1 : 0);
    if (velocity)
    {
      steps.emplace_back(std::stoi(name.substr(9)), name);
    }
  }
  for (int i = 0; i < reader->GetNumberOfCellArrays(); ++i)
  {
    reader->SetCellArrayStatus(reader->GetCellArrayName(i), 0);
  }
  std::sort(steps.begin(), steps.end());
  std::cout << steps.size() << " velocity steps, " << steps.front().first << " .. "
            << steps.back().first << std::endl;
  reader->Update();
  auto* grid = reader->GetOutput();
  const vtkIdType n = grid->GetNumberOfPoints();
  std::cout << n << " points, " << grid->GetNumberOfCells() << " cells" << std::endl;

  std::ofstream raw(outDir + "/velocity.f32", std::ios::binary);
  std::vector<float> buffer(static_cast<size_t>(n) * 3);
  for (const auto& step : steps)
  {
    auto* array = grid->GetPointData()->GetArray(step.second.c_str());
    for (vtkIdType i = 0; i < n; ++i)
    {
      double t[3];
      array->GetTuple(i, t);
      buffer[static_cast<size_t>(i) * 3 + 0] = static_cast<float>(t[0]);
      buffer[static_cast<size_t>(i) * 3 + 1] = static_cast<float>(t[1]);
      buffer[static_cast<size_t>(i) * 3 + 2] = static_cast<float>(t[2]);
    }
    raw.write(reinterpret_cast<const char*>(buffer.data()),
      static_cast<std::streamsize>(buffer.size() * sizeof(float)));
  }
  raw.close();

  std::ofstream info(outDir + "/velocity.txt");
  info << n << " " << steps.size() << "\n";
  for (const auto& step : steps)
  {
    info << step.first << "\n";
  }

  vtkNew<vtkUnstructuredGrid> mesh;
  mesh->CopyStructure(grid);
  vtkNew<vtkXMLUnstructuredGridWriter> writer;
  writer->SetFileName((outDir + "/mesh.vtu").c_str());
  writer->SetInputData(mesh);
  writer->SetDataModeToAppended();
  writer->EncodeAppendedDataOff();
  writer->SetCompressorTypeToZLib();
  writer->Write();
  std::cout << "wrote " << outDir << "/velocity.f32 and mesh.vtu" << std::endl;
  return 0;
}
