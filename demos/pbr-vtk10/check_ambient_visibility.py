"""Check ambient visibility against simple, independently specified geometry."""
import os
import json
from pathlib import Path

import numpy as np
from vtkmodules.vtkFiltersSources import vtkPlaneSource

from render_tissue_torso import ambient_visibility, binary_opening, blur_environment, vtkTriangleFilter


def main():
    plane = vtkPlaneSource()
    plane.SetOrigin(-5, -5, 0)
    plane.SetPoint1(5, -5, 0)
    plane.SetPoint2(-5, 5, 0)
    plane.SetXResolution(10)
    plane.SetYResolution(10)
    triangles = vtkTriangleFilter()
    triangles.SetInputConnection(plane.GetOutputPort())
    triangles.Update()
    mesh = triangles.GetOutput()
    grid = {'origin_xyz':[-32,-32,-32], 'spacing_xyz':[1,1,1], 'dimensions_xyz':[64,64,64]}
    occupancy = np.zeros((64,64,64), dtype=np.uint16)
    empty = ambient_visibility(mesh, occupancy, 1, grid)
    assert np.all(empty == 1)
    occupancy[35:42] = 2
    overhead = ambient_visibility(mesh, occupancy, 1, grid)
    assert overhead.mean() < .6
    own_label = ambient_visibility(mesh, occupancy, 2, grid)
    assert np.all(own_label == 1)
    occupancy[:] = 0
    occupancy[20:29] = 2
    behind = ambient_visibility(mesh, occupancy, 1, grid)
    assert np.all(behind == 1)
    constant = np.full((20,40,4), .4, dtype=np.float32)
    assert np.allclose(blur_environment(constant, 2), constant)
    mask = np.zeros((7,7,7), dtype=bool)
    mask[2:5,2:5,2:5] = True
    mask[0,0,0] = True
    opened = binary_opening(mask)
    assert opened.sum() == 27 and not opened[0,0,0] and opened[2:5,2:5,2:5].all()
    report = {'empty_visibility':float(empty.mean()), 'overhead_visibility':float(overhead.mean()),
              'self_label_visibility':float(own_label.mean()), 'behind_surface_visibility':float(behind.mean()),
              'gaussian_constant_radiance_preserved':True, 'skin_opening_removes_island_preserves_cube':True}
    path = Path(os.environ['VTK_PBR_WORK']) / 'verification/ambient-visibility-checks.json'
    path.write_text(json.dumps(report, indent=2) + '\n')
    print('Passed empty, overhead, own-label, behind-surface, and constant-radiance checks.')


if __name__ == '__main__':
    main()
