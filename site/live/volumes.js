import { gunzip } from './assets.js';

/** @typedef {import('@kitware/vtk-wasm').VtkNamespace} VtkNamespace */
/** @typedef {import('@kitware/vtk-wasm').StandaloneSession} StandaloneSession */
/** @typedef {import('@kitware/vtk-wasm').vtkImageData} vtkImageData */
/** @typedef {import('@kitware/vtk-wasm').vtkColorTransferFunction} vtkColorTransferFunction */
/** @typedef {import('@kitware/vtk-wasm').vtkPiecewiseFunction} vtkPiecewiseFunction */
/** @typedef {import('./config').Transfer2D} Transfer2D */
/** @typedef {{ shift?: number, scale?: number }} OpacityAdjust */
/** @typedef {import('@kitware/vtk-wasm').vtkWebGPUVolumeRayCastMapper} vtkWebGPUVolumeRayCastMapper */

/**
 * A volume in docs/live/data/manifest.json, written by prepare.py.
 * @typedef {object} VolumeInfo
 * @property {string} file gzip-compressed little-endian voxels in VTK point order
 * @property {number} bytes
 * @property {[number, number, number]} dimensions
 * @property {number} components
 * @property {keyof typeof TYPED} type
 * @property {[number, number, number]} spacing
 * @property {[number, number, number]} origin
 * @property {{ slope?: number, intercept?: number, unit?: string, log?: boolean, low?: number, high?: number }} [rescale]
 * @property {Record<string, string>} [labels] structure names by label value, for a label map
 */

const TYPED = { uint8: Uint8Array, int8: Int8Array, uint16: Uint16Array, int16: Int16Array, float32: Float32Array };
const TABLE_SIZE = 256;
// Sample distances in voxels, finest first. While the view changes the WebGPU mapper takes
// adaptive steps from the `moving` base, up to six times as long where a block of the volume is
// even, which is what keeps the frame rate up. Those steps leave rings wherever a steep opacity
// ramp crosses the planes the samples lie on, so the frame the view comes to rest on is drawn
// again at the fixed `still` step with a jittered start, which turns the rings into fine noise.
// The coarser levels are for GPUs that cannot keep the first one up.
/** @typedef {{ moving: number, still: number }} Pace */
/** @type {Pace[]} */
export const PACES = [{ moving: 1, still: 0.5 }, { moving: 1.4, still: 0.5 }, { moving: 2, still: 0.7 }, { moving: 2.8, still: 1 }];

// Transfer function points in scenes.json are in the volume's own units (HU for the CT), and the
// voxels are stored with a linear rescale; a log-scaled volume is described in stored units.
/**
 * @param {VolumeInfo} info
 * @param {number} value
 */
function stored(info, value) {
  const r = info.rescale;
  return !r || r.log ? value : (value - r.intercept) / r.slope;
}

/**
 * @param {VtkNamespace} vtk
 * @param {StandaloneSession} session
 * @param {VolumeInfo} info
 * @param {Uint8Array<ArrayBuffer>} bytes
 */
export async function imageFromVolume(vtk, session, info, bytes) {
  const raw = await gunzip(bytes);
  const Type = TYPED[info.type];
  if (!Type) throw new Error(`Unsupported voxel type ${info.type}`);
  const values = new Type(raw.buffer, raw.byteOffset, raw.byteLength / Type.BYTES_PER_ELEMENT);
  const expected = info.dimensions.reduce((a, b) => a * b, 1) * info.components;
  if (values.length !== expected) throw new Error(`Unexpected size for ${info.file}`);
  const image = vtk.vtkImageData();
  image.setDimensions(...info.dimensions);
  image.setSpacing(...info.spacing);
  image.setOrigin(...info.origin);
  image.getPointData().setScalars(session.typedArrayInterface.toVTKAoSArray(values, info.components, 'scalars'));
  return image;
}

/**
 * @param {vtkColorTransferFunction} fn
 * @param {VolumeInfo} info
 * @param {number[][]} points [value, r, g, b]
 */
function fillColor(fn, info, points) {
  fn.removeAllPoints();
  for (const [x, r, g, b] of points) fn.addRGBPoint(stored(info, x), r, g, b);
}

/**
 * @param {vtkPiecewiseFunction} fn
 * @param {VolumeInfo} info
 * @param {[number, number][]} points
 * @param {OpacityAdjust} [adjust]
 */
function fillOpacity(fn, info, points, { shift = 0, scale = 1 } = {}) {
  fn.removeAllPoints();
  for (const [x, a] of points) fn.addPoint(stored(info, x + shift), Math.min(1, a * scale));
}

// A transfer table over (scalar, gradient magnitude). A narrow window in scalar draws a shell
// through the field and `haze` keeps a faint glow over part of the range for context. Opacity above
// `cutoff` on the gradient axis is removed: the steep skin where a structure meets the empty
// background crosses every scalar value on its way, so a one-dimensional function cannot tell it
// from the inside, but its gradient can. A cutoff of 1 leaves the function one-dimensional.
/**
 * @param {Float32Array} values RGBA, TABLE_SIZE² of them
 * @param {Transfer2D} table
 */
function fillTable(values, { center, width, peak, haze = 0, hazeRange = [0, 1], cutoff = 1, colors }) {
  const step = (a, b, t) => Math.min(1, Math.max(0, (t - a) / (b - a)));
  for (let y = 0; y < TABLE_SIZE; y += 1) {
    const g = y / (TABLE_SIZE - 1);
    const keep = cutoff >= 1 ? 1 : 1 - step(cutoff - 0.03, cutoff + 0.03, g);
    for (let x = 0; x < TABLE_SIZE; x += 1) {
      const t = x / (TABLE_SIZE - 1);
      const k = 4 * (y * TABLE_SIZE + x);
      const [r, gg, b] = ramp(colors, t);
      const shell = peak * Math.exp(-(((t - center) / width) ** 4));
      const fog = haze * step(hazeRange[0] - 0.05, hazeRange[0] + 0.05, t) * (1 - step(hazeRange[1] - 0.05, hazeRange[1] + 0.05, t));
      values[k] = r;
      values[k + 1] = gg;
      values[k + 2] = b;
      values[k + 3] = Math.min(1, (shell + fog) * keep);
    }
  }
}

/**
 * @param {number[][]} colors [t, r, g, b] in increasing t
 * @param {number} t
 */
function ramp(colors, t) {
  let i = 0;
  while (i < colors.length - 2 && t > colors[i + 1][0]) i += 1;
  const [t0, ...c0] = colors[i];
  const [t1, ...c1] = colors[i + 1];
  const u = Math.min(1, Math.max(0, (t - t0) / (t1 - t0 || 1)));
  return c0.map((v, j) => v + (c1[j] - v) * u);
}

export class VolumeProp {
  /**
   * @param {object} options
   * @param {VtkNamespace} options.vtk
   * @param {StandaloneSession} options.session
   * @param {boolean} options.webgpu
   * @param {import('./config').VolumeDef} options.def
   * @param {VolumeInfo} options.info
   * @param {vtkImageData} options.image
   * @param {vtkImageData | null} options.mask
   * @param {VolumeInfo | null} options.maskInfo
   * @param {Record<string, number[]>} options.labelPresets
   * @param {Pace} [options.pace] the sample distances to start from
   */
  constructor({ vtk, session, webgpu, def, info, image, mask, maskInfo, labelPresets, pace = PACES[0] }) {
    this.vtk = vtk;
    this.session = session;
    this.webgpu = webgpu;
    this.def = def;
    this.info = info;
    this.image = image;
    this.mask = mask;
    this.objects = [];
    const p = def.property || {};
    this.adjust = { shift: 0, scale: 1 };
    /** @type {import('./config').VolumeLook} */
    this.look = def.presets?.[def.preset] || { color: p.color || [[0, 1, 1, 1], [255, 1, 1, 1]], opacity: p.opacity || [[0, 0], [255, 1]] };
    this.mapper = this.track(vtk.vtkGPUVolumeRayCastMapper());
    this.mapper.setInputData(image);
    this.mapper.setBlendModeToComposite();
    this.property = this.track(vtk.vtkVolumeProperty());
    this.property.setInterpolationTypeToLinear();
    this.property.setShade(p.shade === false ? 0 : 1);
    this.property.setAmbient(p.ambient ?? 0.2);
    this.property.setDiffuse(p.diffuse ?? 0.75);
    this.property.setSpecular(p.specular ?? 0.25);
    this.property.setSpecularPower(p.specularPower ?? 30);
    this.property.setScalarOpacityUnitDistance(p.unitDistance ?? Math.min(...info.spacing));
    this.color = this.track(vtk.vtkColorTransferFunction());
    this.opacity = this.track(vtk.vtkPiecewiseFunction());
    fillColor(this.color, info, this.look.color);
    fillOpacity(this.opacity, info, this.look.opacity);
    this.property.setColor(this.color);
    this.property.setScalarOpacity(this.opacity);
    if (mask) this.applyLabels(mask, maskInfo, labelPresets);
    if (def.transfer2D) {
      this.table2D = { ...def.transfer2D };
      this.tableImage = this.track(vtk.vtkImageData());
      this.tableImage.setDimensions(TABLE_SIZE, TABLE_SIZE, 1);
      this.tableArray = this.track(session.typedArrayInterface.toVTKAoSArray(new Float32Array(TABLE_SIZE * TABLE_SIZE * 4), 4, 'transfer'));
      this.tableImage.getPointData().setScalars(this.tableArray);
      this.updateTable();
      this.set2D(def.transfer2D.enabled !== false);
    }
    if (def.clip) {
      this.plane = this.track(vtk.vtkPlane());
      this.plane.setNormal(...def.clip.normal);
      this.setClip(def.clip.value ?? 0);
      this.mapper.addClippingPlane(this.plane);
    }
    this.setSampling(pace, false);
    this.setScattering(def.scattering ?? 0);
    this.volume = this.track(vtk.vtkVolume());
    this.volume.setMapper(this.mapper);
    this.volume.setProperty(this.property);
  }

  /**
   * @template {import('@kitware/vtk-wasm').vtkObject} T
   * @param {T} object
   * @returns {T}
   */
  track(object) {
    this.objects.push(object);
    return object;
  }

  /**
   * @param {vtkImageData} mask
   * @param {VolumeInfo} maskInfo
   * @param {Record<string, number[]>} presets colors by structure name
   */
  applyLabels(mask, maskInfo, presets) {
    this.mapper.setMaskInput(mask);
    this.mapper.setMaskTypeToLabelMap();
    this.mapper.setMaskBlendFactor(this.def.maskBlend ?? 0.85);
    const labels = this.def.labels || {};
    this.labelOpacities = [];
    for (const [id, name] of Object.entries(maskInfo.labels || {})) {
      const spec = labels[name] || labels['*'];
      if (!spec) continue;
      const rgb = spec.color || presets?.[name] || [1, 1, 1];
      const color = this.track(this.vtk.vtkColorTransferFunction());
      fillColor(color, this.info, [[-1000, ...rgb], [3000, ...rgb]]);
      const opacity = this.track(this.vtk.vtkPiecewiseFunction());
      fillOpacity(opacity, this.info, spec.opacity);
      this.labelOpacities.push([opacity, spec.opacity]);
      this.property.setLabelColor(Number(id), color);
      this.property.setLabelScalarOpacity(Number(id), opacity);
    }
  }

  // The bounds of the volume along the clip normal, so a slider in [0, 1] sweeps the whole of it.
  /** @param {number} value */
  setClip(value) {
    const b = this.image.getBounds();
    const n = this.def.clip.normal;
    const len = Math.hypot(...n);
    const center = [(b[0] + b[1]) / 2, (b[2] + b[3]) / 2, (b[4] + b[5]) / 2];
    const half = 0.5 * Math.abs((b[1] - b[0]) * n[0] / len) + 0.5 * Math.abs((b[3] - b[2]) * n[1] / len) + 0.5 * Math.abs((b[5] - b[4]) * n[2] / len);
    const d = (2 * value - 1) * half * 1.02;
    this.plane.setOrigin(center[0] + d * n[0] / len, center[1] + d * n[1] / len, center[2] + d * n[2] / len);
  }

  // Labelled voxels take their opacity from their label, so a threshold moves those functions too.
  /** @param {OpacityAdjust} adjust */
  setOpacityAdjust(adjust) {
    Object.assign(this.adjust, adjust);
    fillOpacity(this.opacity, this.info, this.look.opacity, this.adjust);
    for (const [fn, points] of this.labelOpacities || []) fillOpacity(fn, this.info, points, this.adjust);
  }

  // The opacity of the densest material, which is what a slider from 0 to 1 can honestly show.
  /** @param {number} value */
  setPeakOpacity(value) {
    const peak = Math.max(...this.look.opacity.map(([, a]) => a));
    this.setOpacityAdjust({ scale: peak > 0 ? value / peak : 1 });
  }

  /** @param {string} name one of the looks in the volume's `presets` */
  setPreset(name) {
    const look = this.def.presets?.[name];
    if (!look) return;
    this.look = look;
    fillColor(this.color, this.info, look.color);
    this.setOpacityAdjust({});
  }

  // A still frame takes even steps from a start that is jittered per pixel. The WebGPU mapper's
  // adaptive steps are for the frames in between: after it skips empty space a ray restarts on the
  // boundary of the block it skipped, which lines the samples of neighboring rays up again and
  // brings the rings back. Either way it skips the blocks the transfer functions leave empty.
  /**
   * @param {Pace} pace
   * @param {boolean} moving whether the view is changing
   */
  setSampling(pace, moving) {
    this.mapper.autoAdjustSampleDistancesOff();
    this.mapper.setSampleDistance(Math.min(...this.info.spacing) * (moving ? pace.moving : pace.still));
    this.mapper.setUseJittering(1);
    if (!this.webgpu) return;
    // The object factory makes VTK's WebGPU mapper in a WebGPU window.
    const mapper = /** @type {vtkWebGPUVolumeRayCastMapper} */ (/** @type {unknown} */ (this.mapper));
    mapper.setAdaptiveSampling(moving);
    mapper.setEmptySpaceSkipping(true);
  }

  // VTK's volumetric shading model: each sample is lit by what reaches it from the lights through
  // the volumes, so they cast shadows on themselves and on each other. The value is the mapper's
  // VolumetricScatteringBlending, the share of that model against gradient shading. Only the
  // WebGPU mapper keeps it up while the view moves, so the WebGL 2 fallback leaves it off.
  /** @param {number} value */
  setScattering(value) {
    if (!this.webgpu) return;
    this.mapper.setVolumetricScatteringBlending(value);
    this.mapper.setGlobalIlluminationReach(value > 0 ? this.def.reach ?? 1 : 0);
  }

  /** @param {boolean} enabled */
  set2D(enabled) {
    this.property.setTransferFunctionMode(enabled ? 1 : 0);
    if (enabled) this.property.setTransferFunction2D(this.tableImage);
  }

  // Writes the table in place: a view of the array is taken each time because it is invalidated
  // when the WebAssembly memory grows.
  /** @param {Partial<Transfer2D>} [changes] */
  updateTable(changes = {}) {
    Object.assign(this.table2D, changes);
    fillTable(this.session.typedArrayInterface.toJSTypedArray(this.tableArray), this.table2D);
    this.tableArray.modified();
    this.tableImage.modified();
    this.property.modified();
  }

  delete() {
    for (const object of this.objects.reverse()) object.$delete();
    this.objects = [];
  }
}
