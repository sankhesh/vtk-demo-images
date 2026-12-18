// The shape of site/live/scenes.json, for the type check.

export type Vec3 = [number, number, number];

export interface Config {
  runtime: {
    /** The `@kitware/vtk-wasm` ES module, relative to docs/. */
    loader: string;
    /** The VTK.wasm bundle, relative to docs/. */
    bundle: string;
    bundleBytes: number;
    /** The VTK version shown until the runtime reports its own. */
    vtk: string;
    package: string;
  };
  environments: Record<string, { label: string; backdrop?: string }>;
  scenes: Scene[];
}

export interface Scene {
  id: string;
  title: string;
  kicker: string;
  summary: string;
  credit: string;
  /** A native render under docs/, or a capture of the live viewer under site/live/posters/. */
  poster: string;
  gallery?: string;
  /** A manifest scene whose textured parts make up the actors. */
  parts?: string;
  environment?: string;
  environmentUp?: Vec3;
  environmentRight?: Vec3;
  backdrop?: boolean;
  lights?: 'pbr' | 'scan' | 'volume' | 'none';
  camera?: { direction?: Vec3; up?: Vec3; zoom?: number; viewAngle?: number };
  deepFramebuffer?: boolean;
  /** Opens in the split view that compares draw order with the deep framebuffer. */
  compare?: boolean;
  /** Material changes for the shading modes the scene offers. */
  phong?: Partial<Material>;
  pbr?: Partial<Material>;
  actors?: Actor[];
  volumes?: VolumeDef[];
  controls: Control[];
}

export interface Material {
  interpolation: 'flat' | 'gouraud' | 'phong' | 'pbr';
  color: Vec3;
  coatColor: Vec3;
  backfaceCulling: boolean;
  metallic: number;
  roughness: number;
  coatStrength: number;
  coatRoughness: number;
  coatIOR: number;
  baseIOR: number;
  anisotropy: number;
  anisotropyRotation: number;
  opacity: number;
  ambient: number;
  diffuse: number;
  specular: number;
  specularPower: number;
  normalScale: number;
}

export interface Actor {
  id: string;
  mesh?: string;
  /** `group:name` of a material preset in the manifest. */
  preset?: string;
  material?: Partial<Material>;
  /** Colors the mesh by its RGB(A) point scalars. */
  scalars?: boolean;
  visible?: boolean;
}

/** Transfer function points: [value, r, g, b] for color and [value, opacity] for opacity. */
export interface VolumeLook {
  color?: [number, number, number, number][];
  opacity?: [number, number][];
}

export interface VolumeDef {
  id: string;
  /** Keys into the manifest's volumes. */
  volume: string;
  mask?: string;
  maskBlend?: number;
  clip?: { normal: Vec3; value?: number };
  property?: VolumeLook & {
    shade?: boolean;
    ambient?: number;
    diffuse?: number;
    specular?: number;
    specularPower?: number;
    unitDistance?: number;
  };
  /** The mapper's VolumetricScatteringBlending, from 0 (gradient shading) to 2. WebGPU only. */
  scattering?: number;
  /** The mapper's GlobalIlluminationReach while scattering is on; 1 by default. */
  reach?: number;
  /** Named transfer functions a select control with the `preset` binding switches between. */
  presets?: Record<string, VolumeLook>;
  /** The preset the volume opens with, in place of the property's own color and opacity. */
  preset?: string;
  /** Looks by structure name for a label map mask; `*` applies to the others. */
  labels?: Record<string, { color?: Vec3; opacity: [number, number][] }>;
  transfer2D?: Transfer2D;
}

export interface Transfer2D {
  enabled?: boolean;
  center: number;
  width: number;
  peak: number;
  cutoff?: number;
  haze?: number;
  hazeRange?: [number, number];
  colors: [number, number, number, number][];
}

export interface Control {
  type: 'slider' | 'toggle' | 'select';
  label: string;
  bind: string;
  value?: number | boolean | string;
  min?: number;
  max?: number;
  step?: number;
  options?: [label: string, value: string | number][];
  actors?: string[] | '*';
  volumes?: string[];
  property?: keyof Material;
  material?: Partial<Material>;
  override?: Record<string, unknown>;
  webgpuOnly?: boolean;
  webgpuLabel?: boolean;
}
