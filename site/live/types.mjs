// Writes TypeScript declarations for the VTK.wasm bundle the viewer loads, so `npm run check`
// types `session.vtk` against that exact build. `vtk-wasm gen-types` reads the per-class
// manifests that VTK ships in the bundle's `types/` directory.
import { execFileSync } from 'node:child_process';
import { mkdirSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const root = new URL('../../', import.meta.url);
const path = (relative) => fileURLToPath(new URL(relative, root));
const { runtime } = JSON.parse(readFileSync(path('site/live/scenes.json'), 'utf8'));
mkdirSync(path('build/live-types'), { recursive: true });
execFileSync('vtk-wasm', ['gen-types', '--url', path(`docs/${runtime.bundle}`), '--out', path('build/live-types/vtk-wasm.d.ts')], { stdio: 'inherit' });
