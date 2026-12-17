// C++ overloads that `vtk-wasm gen-types` leaves out. The generator keeps one signature per method
// name, while VTK.wasm calls whichever overload matches the arguments, so the overloads the viewer
// calls are declared here.
import type { VtkRef } from '@kitware/vtk-wasm';

declare module '@kitware/vtk-wasm' {
  interface vtkAlgorithm {
    update(): void;
  }

  // The generator keeps the per-component forms, and for SetColor the gray one.
  interface vtkVolumeProperty {
    setShade(value: number): void;
    setAmbient(value: number): void;
    setDiffuse(value: number): void;
    setSpecular(value: number): void;
    setSpecularPower(value: number): void;
    setScalarOpacityUnitDistance(distance: number): void;
    setColor(function_: VtkRef<'vtkColorTransferFunction'>): void;
    setScalarOpacity(function_: VtkRef<'vtkPiecewiseFunction'>): void;
    setTransferFunction2D(function_: VtkRef<'vtkImageData'>): void;
  }
}
