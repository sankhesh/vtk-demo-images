import { decodeImage, decodeRGBE, Downloads, environmentToSRGB8, halveRGBA, polyDataFromVTP, textureFromPixels } from './assets.js';
import { imageFromVolume, PACES, VolumeProp } from './volumes.js';

/** @typedef {import('./config').Vec3} Vec3 */
/** @typedef {import('./config').Scene} Scene */
/** @typedef {import('@kitware/vtk-wasm').VtkNamespace} VtkNamespace */
/** @typedef {import('./config').Actor} ActorDef */
/** @typedef {import('./config').Material} Material */
/** @typedef {import('./config').Control} Control */
/** @typedef {import('@kitware/vtk-wasm').vtkObject} vtkObject */
/** @typedef {import('@kitware/vtk-wasm').vtkRenderer} vtkRenderer */
/** @typedef {import('@kitware/vtk-wasm').vtkCamera} vtkCamera */
/** @typedef {import('@kitware/vtk-wasm').vtkActor} vtkActor */
/** @typedef {import('@kitware/vtk-wasm').vtkLight} vtkLight */
/** @typedef {import('@kitware/vtk-wasm').vtkSkybox} vtkSkybox */
/** @typedef {import('@kitware/vtk-wasm').vtkTexture} vtkTexture */
/** @typedef {{ baseColor?: vtkTexture, orm?: vtkTexture, normal?: vtkTexture }} Textures */
/** @typedef {{ actor: vtkActor, def: ActorDef, textures: Textures }} ActorEntry */
// VTK's object factory hands out backend classes: in a WebGPU window, the renderer is a
// vtkWebGPURenderer and the volume mapper is usually VTK's WebGPU one; in WebGL 2 the window is a
// vtkWebAssemblyOpenGLRenderWindow. The code casts to these where it relies on them, through
// unknown where the generated interfaces of a class and its subclass do not overlap.
/** @typedef {import('@kitware/vtk-wasm').vtkWebGPURenderer} vtkWebGPURenderer */
/** @typedef {import('@kitware/vtk-wasm').vtkWebGPUVolumeRayCastMapper} vtkWebGPUVolumeRayCastMapper */
/** @typedef {import('@kitware/vtk-wasm').vtkWebAssemblyOpenGLRenderWindow} vtkWebAssemblyOpenGLRenderWindow */
/** @typedef {import('@kitware/vtk-wasm').vtkInteractorStyleSwitch} vtkInteractorStyleSwitch */

// Asks the volume mapper the object factory hands out for a method only VTK's WebGPU mapper has.
// Constructing the WebGPU class by name would answer too, but logs errors where it is missing.
/** @param {VtkNamespace} vtk */
function hasWebGPUVolumeMapper(vtk) {
  const mapper = /** @type {Partial<vtkWebGPUVolumeRayCastMapper>} */ (/** @type {unknown} */ (vtk.vtkGPUVolumeRayCastMapper()));
  try {
    return typeof mapper.getAdaptiveSampling === 'function';
  } catch {
    return false;
  } finally {
    mapper.$delete();
  }
}

const INTERPOLATION = { flat: 0, gouraud: 1, phong: 2, pbr: 3 };
const SCALAR_SETTERS = [
  ['metallic', 'setMetallic'], ['roughness', 'setRoughness'], ['coatStrength', 'setCoatStrength'],
  ['coatRoughness', 'setCoatRoughness'], ['coatIOR', 'setCoatIOR'], ['baseIOR', 'setBaseIOR'],
  ['anisotropy', 'setAnisotropy'], ['anisotropyRotation', 'setAnisotropyRotation'], ['opacity', 'setOpacity'],
  ['ambient', 'setAmbient'], ['diffuse', 'setDiffuse'], ['specular', 'setSpecular'],
  ['specularPower', 'setSpecularPower'], ['normalScale', 'setNormalScale'],
];
// A `fixed` rig is placed in the frame of the opening view (x right, y up, z towards the viewer)
// and then stays where it is as the camera moves, so the shadows of volumetric scattering hold
// still on the model and VTK does not have to follow the lights through the volumes again. It
// has two lights because every sample of a scattering volume looks towards each of them.
/** @type {Record<string, { type: 'camera' | 'scene' | 'fixed', lights: [position: Vec3, color: Vec3, intensity: number][] }>} */
const LIGHT_RIGS = {
  pbr: { type: 'scene', lights: [[[1, 2, 3], [1, 0.95, 0.88], 0.9], [[-2, 0.7, 1], [0.65, 0.78, 1], 0.4]] },
  scan: { type: 'camera', lights: [[[-0.6, 0.8, 1], [1, 1, 1], 0.85], [[0.8, 0.1, 0.6], [1, 1, 1], 0.45], [[0.2, -0.6, -1], [1, 1, 1], 0.3]] },
  volume: { type: 'fixed', lights: [[[-0.8, 0.9, 1], [1, 1, 1], 1], [[1, 0.1, 0.5], [1, 1, 1], 0.4]] },
  none: { type: 'scene', lights: [] },
};
/** @type {Record<'bottom' | 'top', Vec3>} */
const BACKGROUND = { bottom: [0.018, 0.022, 0.03], top: [0.075, 0.09, 0.12] };
/** @type {Record<'x' | 'y' | 'z', Vec3>} */
const AXES = { x: [1, 0, 0], y: [0, 1, 0], z: [0, 0, 1] };

export class Viewer {
  /**
   * @param {object} options
   * @param {import('./runtime.js').Runtime} options.context
   * @param {HTMLCanvasElement} options.canvas
   * @param {any} options.manifest the contents of docs/live/data/manifest.json
   * @param {Record<string, any>} options.environments the environments in scenes.json
   * @param {URL} options.base the URL that data paths are relative to
   * @param {boolean} [options.floatTextures] whether the GPU can filter 32-bit float textures
   * @param {(stats: { fps: number }) => void} [options.onFrame]
   * @param {import('./assets.js').ProgressCallback} [options.onProgress]
   */
  constructor({ context, canvas, manifest, environments, base, floatTextures = true, onFrame, onProgress }) {
    this.vtk = context.vtk;
    this.session = context.session;
    this.backend = context.backend;
    this.canvas = canvas;
    this.floatTextures = floatTextures;
    this.manifest = manifest;
    this.environmentInfo = environments;
    this.base = base;
    this.onFrame = onFrame;
    this.downloads = new Downloads(onProgress);
    /** @type {Map<string, Promise<vtkTexture>>} */
    this.environmentCache = new Map();
    /** @type {Map<string, Promise<vtkTexture>>} */
    this.textureCache = new Map();
    /** @type {vtkObject[]} VTK objects the scene owns, deleted with it */
    this.objects = [];
    /** @type {Map<string, ActorEntry>} */
    this.actors = new Map();
    /** @type {Map<string, VolumeProp>} */
    this.volumes = new Map();
    /** @type {vtkLight[]} */
    this.lights = [];
    /** @type {vtkSkybox | null} */
    this.skybox = null;
    this.dirty = false;
    this.frameRequested = false;
    this.rendering = null;
    // The sample distances of the volumes as an index into PACES, and how the frames have paced.
    this.pace = { level: 0, finest: 0, chained: false, last: 0, frames: 0, time: 0 };
    // Whether the volumes are sampled for a view that is changing, and the wait to settle it.
    this.moving = false;
    this.settleTimer = 0;
    // The key light of a fixed rig, in degrees about the opening view's up axis.
    this.keyLight = 0;
    this.orbit = { enabled: true, degreesPerSecond: 9, last: 0 };
    this.split = { enabled: false, position: 0.5 };
    this.framing = { offset: [0, 0], fit: 1 };
    this.syncing = false;
    this.loadToken = 0;
    /** @type {Scene | null} */
    this.scene = null;
    this.state = {};
  }

  get webgpu() {
    return this.backend === 'webgpu';
  }

  get renderers() {
    return this.split.enabled ? [this.main, this.compare] : [this.main];
  }

  url(path) {
    return new URL(path, this.base).href;
  }

  async init() {
    const { vtk } = this;
    const selector = this.session.registerCanvas('!vtk-live-canvas', this.canvas);
    this.renderWindow = vtk.vtkRenderWindow();
    if (this.webgpu) {
      const hardware = vtk.vtkWebAssemblyHardwareWindow();
      hardware.setCanvasSelector(selector);
      this.renderWindow.setHardwareWindow(hardware);
    } else {
      /** @type {vtkWebAssemblyOpenGLRenderWindow} */ (this.renderWindow).setCanvasSelector(selector);
    }
    this.main = this.makeRenderer();
    this.renderWindow.addRenderer(this.main);
    this.interactor = vtk.vtkWebAssemblyRenderWindowInteractor();
    this.interactor.setCanvasSelector(selector);
    this.interactor.setRenderWindow(this.renderWindow);
    /** @type {vtkInteractorStyleSwitch} */ (this.interactor.getInteractorStyle()).setCurrentStyleToTrackballCamera();
    const frames = [];
    this.renderWindow.$observe('EndEvent', () => {
      const now = performance.now();
      frames.push(now);
      while (frames.length && now - frames[0] > 1000) frames.shift();
      this.onFrame?.({ fps: frames.length > 1 ? (frames.length - 1) / ((now - frames[0]) / 1000) : 0 });
    });
    this.mainCamera = this.main.getActiveCamera();
    this.observeCamera(this.mainCamera);
    // VTK.wasm bundles that leave out VTK's WebGPU volume mapper hand out the OpenGL one, which
    // cannot draw into a WebGPU window.
    this.volumeSupport = !this.webgpu || hasWebGPUVolumeMapper(vtk);
    const rect = this.canvas.parentElement.getBoundingClientRect();
    const width = Math.max(1, Math.round(rect.width * devicePixelRatio));
    const height = Math.max(1, Math.round(rect.height * devicePixelRatio));
    this.canvas.width = width;
    this.canvas.height = height;
    this.renderWindow.setSize(width, height);
    await this.renderWindow.initialize();
    this.interactor.start();
    await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  }

  makeRenderer() {
    const renderer = this.vtk.vtkRenderer();
    renderer.setBackground(...BACKGROUND.bottom);
    renderer.setBackground2(...BACKGROUND.top);
    renderer.gradientBackgroundOn();
    renderer.automaticLightCreationOff();
    return renderer;
  }

  /** @param {vtkCamera} camera */
  observeCamera(camera) {
    camera.$observe('ModifiedEvent', () => {
      if (this.syncing || !this.split.enabled) return;
      const other = camera.$id === this.mainCamera.$id ? this.compareCamera : this.mainCamera;
      if (other) this.copyCamera(camera, other);
    });
  }

  // The generated types return VTK's fixed-size arrays as number[], hence the casts.
  /**
   * @param {vtkCamera} from
   * @param {vtkCamera} to
   */
  copyCamera(from, to) {
    this.syncing = true;
    try {
      to.setPosition(.../** @type {Vec3} */ (from.getPosition()));
      to.setFocalPoint(.../** @type {Vec3} */ (from.getFocalPoint()));
      to.setViewUp(.../** @type {Vec3} */ (from.getViewUp()));
      to.setViewAngle(from.getViewAngle());
      to.setClippingRange(.../** @type {[number, number]} */ (from.getClippingRange()));
    } finally {
      this.syncing = false;
    }
  }

  requestRender() {
    this.dirty = true;
    this.scheduleFrame();
  }

  // Turns the camera by a mouse drag in CSS pixels. VTK's trackball style divides horizontal
  // motion by the window width and vertical motion by its height, so on this full-width canvas a
  // drag across a tall model barely turned it; this applies the vertical rate to both axes.
  rotate(dx, dy) {
    const degreesPerPixel = 200 / Math.max(1, this.canvas.clientHeight);
    const camera = this.mainCamera;
    camera.azimuth(-dx * degreesPerPixel);
    camera.elevation(dy * degreesPerPixel);
    camera.orthogonalizeViewUp();
    for (const renderer of this.renderers) renderer.resetCameraClippingRange();
    this.requestRender();
  }

  scheduleFrame() {
    if (this.frameRequested) return;
    this.frameRequested = true;
    requestAnimationFrame((time) => this.frame(time));
  }

  async frame(time) {
    this.frameRequested = false;
    if (!this.scene) return;
    if (this.rendering) {
      this.scheduleFrame();
      return;
    }
    // Only a frame that the one before it asked for says how long a frame takes.
    const chained = this.pace.chained;
    if (chained && this.pace.last) this.paceVolumes(time - this.pace.last);
    this.pace.chained = false;
    this.pace.last = time;
    const orbiting = this.orbit.enabled && !this.interacting && !document.hidden;
    if (orbiting || this.interacting || chained) this.setMoving(true);
    if (orbiting) {
      const dt = this.orbit.last ? Math.min(0.1, (time - this.orbit.last) / 1000) : 0;
      if (dt > 0) {
        this.main.getActiveCamera().azimuth(this.orbit.degreesPerSecond * dt);
        this.main.resetCameraClippingRange();
        this.dirty = true;
      }
      this.orbit.last = time;
    } else {
      this.orbit.last = 0;
    }
    if (this.dirty) {
      this.dirty = false;
      try {
        this.rendering = this.renderWindow.render();
        await this.rendering;
      } finally {
        this.rendering = null;
      }
    }
    if (orbiting || this.dirty) {
      this.pace.chained = true;
      this.scheduleFrame();
    } else if (this.moving) {
      this.settle();
    }
  }

  // Volumes are sampled coarsely while the view changes and finely once it rests.
  /** @param {boolean} moving */
  setMoving(moving) {
    clearTimeout(this.settleTimer);
    if (this.moving === moving) return;
    this.moving = moving;
    for (const prop of this.volumes.values()) prop.setSampling(PACES[this.pace.level], moving);
  }

  // Draws the resting frame once nothing has asked for another for a moment. A held pointer
  // waits for its release, which schedules a frame and so comes back here.
  settle() {
    clearTimeout(this.settleTimer);
    this.settleTimer = setTimeout(() => {
      if (this.interacting || !this.scene) return;
      this.setMoving(false);
      this.requestRender();
    }, 160);
  }

  // Volumes are the scenes whose frame time follows a setting: the sample distance. Coarsen it
  // when frames come slower than 20 a second, so a phone stays interactive, and refine it again
  // when there is room. A step that proved too slow for the scene is not tried twice. VTK's
  // OpenGL mapper does the same from its own draw times; the WebGPU mapper has no such feedback.
  /** @param {number} interval milliseconds between two frames drawn back to back */
  paceVolumes(interval) {
    const pace = this.pace;
    if (!this.volumes.size) return;
    pace.frames += 1;
    pace.time += interval;
    if (pace.time < 1500 || pace.frames < 3) return;
    const fps = (1000 * pace.frames) / pace.time;
    pace.frames = 0;
    pace.time = 0;
    let level = pace.level;
    if (fps < 20 && level < PACES.length - 1) {
      level += 1;
      pace.finest = level;
    } else if (fps > 50 && level > pace.finest) {
      level -= 1;
    }
    if (level === pace.level) return;
    pace.level = level;
    for (const prop of this.volumes.values()) prop.setSampling(PACES[level], this.moving);
    this.dirty = true;
  }

  setOrbit(enabled) {
    this.orbit.enabled = enabled;
    this.orbit.last = 0;
    this.scheduleFrame();
  }

  setInteracting(active) {
    this.interacting = active;
    if (!active) this.scheduleFrame();
  }

  async idle() {
    while (this.rendering) await this.rendering;
  }

  async environmentTexture(key, backdrop = false) {
    const cacheKey = `${key}${backdrop ? ':backdrop' : ''}`;
    if (this.environmentCache.has(cacheKey)) return this.environmentCache.get(cacheKey);
    const promise = (async () => {
      const info = this.manifest.environments[key];
      if (!info) throw new Error(`Unknown environment ${key}`);
      const bytes = await this.downloads.get(this.url(`data/${info.file}`), info.bytes);
      let image = { pixels: await decodeRGBE(bytes, info.width, info.height, info.gain), width: info.width, height: info.height };
      if (this.floatTextures) {
        return textureFromPixels(this.vtk, this.session, image.pixels, image.width, image.height, 4, { mipmap: true }).texture;
      }
      // VTK's WebGPU image-based lighting fails validation when it cannot filter a float32
      // environment, and WebGL without OES_texture_float_linear cannot mipmap one, so this device
      // gets an 8-bit sRGB copy that keeps the light above 1.0 (see environmentToSRGB8).
      while (!backdrop && image.width > 512) image = halveRGBA(image.pixels, image.width, image.height);
      const pixels = environmentToSRGB8(image.pixels, image.width, image.height, { conserveEnergy: !backdrop });
      return textureFromPixels(this.vtk, this.session, pixels, image.width, image.height, 4, { mipmap: true, srgb: true }).texture;
    })();
    this.environmentCache.set(cacheKey, promise);
    return promise;
  }

  async materialTexture(key, srgb) {
    const cacheKey = `${key}:${srgb}`;
    if (this.textureCache.has(cacheKey)) return this.textureCache.get(cacheKey);
    const promise = (async () => {
      const info = this.manifest.textures[key];
      const bytes = await this.downloads.get(this.url(`data/${info.file}`), info.bytes);
      const { pixels, width, height } = await decodeImage(bytes);
      const { texture } = textureFromPixels(this.vtk, this.session, pixels, width, height, 4, { srgb });
      return texture;
    })();
    this.textureCache.set(cacheKey, promise);
    return promise;
  }

  /** @param {Scene} scene */
  sceneActors(scene) {
    if (scene.parts) {
      return this.manifest.scenes[scene.parts].parts.map((part) => ({
        id: part.name,
        mesh: part.mesh,
        part,
        material: { interpolation: 'pbr', color: part.color, metallic: part.metallic, roughness: part.roughness, normalScale: part.normalScale },
      }));
    }
    return (scene.actors || []).map((actor) => {
      if (!actor.preset) return actor;
      const [group, name] = actor.preset.split(':');
      const details = this.manifest.scenes[group];
      const preset = name === 'skin' ? details.skin : details.materials[name];
      return {
        ...actor,
        material: {
          interpolation: 'pbr',
          color: preset.color_srgb,
          metallic: preset.metallic,
          roughness: preset.roughness,
          baseIOR: preset.base_ior,
          coatIOR: preset.coat_ior,
          coatStrength: preset.coat_strength,
          coatRoughness: preset.coat_roughness,
          coatColor: preset.coat_color,
          opacity: preset.opacity,
          backfaceCulling: preset.backface_culling,
          ...actor.material,
        },
      };
    });
  }

  /** @param {Scene} scene */
  async loadScene(scene) {
    const token = ++this.loadToken;
    this.downloads.reset();
    const actors = this.sceneActors(scene);
    const environment = scene.environment || null;
    const meshBytes = await Promise.all(actors.map((a) => this.downloads.get(this.url(`data/${this.manifest.meshes[a.mesh].file}`), this.manifest.meshes[a.mesh].bytes)));
    const textures = await Promise.all(actors.map(async (a) => {
      if (!a.part) return {};
      const out = {};
      if (a.part.baseColor) out.baseColor = await this.materialTexture(a.part.baseColor, true);
      if (a.part.orm) out.orm = await this.materialTexture(a.part.orm, false);
      if (a.part.normal) out.normal = await this.materialTexture(a.part.normal, false);
      return out;
    }));
    const volumeDefs = scene.volumes || [];
    const volumeKeys = [...new Set(volumeDefs.flatMap((v) => [v.volume, v.mask].filter(Boolean)))];
    const volumeBytes = await Promise.all(volumeKeys.map((key) => {
      const info = this.manifest.volumes[key];
      return this.downloads.get(this.url(`data/${info.file}`), info.bytes);
    }));
    const envTexture = environment ? await this.environmentTexture(environment) : null;
    const backdropKey = environment ? this.environmentInfo[environment]?.backdrop : null;
    const backdropTexture = backdropKey ? await this.environmentTexture(backdropKey, true) : null;
    if (token !== this.loadToken) return false;
    await this.idle();
    this.clearScene();
    this.scene = scene;
    this.state = { environment, backdrop: !!scene.backdrop, deepFramebuffer: !!scene.deepFramebuffer, shading: 'default', overrides: {} };
    // A new scene starts from the step the last one settled on and may refine from there.
    Object.assign(this.pace, { finest: 0, frames: 0, time: 0 });
    this.setMoving(false);
    this.keyLight = 0;
    // The debug view is a renderer setting, so it would otherwise outlive the scene that set it.
    this.setDebugView(0);
    for (let i = 0; i < actors.length; i += 1) {
      const actor = this.buildActor(actors[i], meshBytes[i], textures[i]);
      this.actors.set(actors[i].id, { actor, def: actors[i], textures: textures[i] });
    }
    const images = new Map();
    for (let i = 0; i < volumeKeys.length; i += 1) {
      images.set(volumeKeys[i], await imageFromVolume(this.vtk, this.session, this.manifest.volumes[volumeKeys[i]], volumeBytes[i]));
    }
    // Images belong to the scene rather than to a volume, because a mask can serve several.
    this.objects.push(...images.values());
    const presets = Object.fromEntries(Object.entries(this.manifest.scenes.torso?.materials || {}).map(([name, m]) => [name, m.color_srgb]));
    for (const def of volumeDefs) {
      const prop = new VolumeProp({
        vtk: this.vtk, session: this.session, webgpu: this.webgpu, def,
        info: this.manifest.volumes[def.volume], image: images.get(def.volume),
        mask: def.mask ? images.get(def.mask) : null, maskInfo: def.mask ? this.manifest.volumes[def.mask] : null,
        labelPresets: presets, pace: PACES[this.pace.level],
      });
      this.volumes.set(def.id, prop);
      this.main.addVolume(prop.volume);
    }
    this.applyLights(scene.lights || 'pbr');
    this.environmentTextureObject = envTexture;
    this.backdropTextureObject = backdropTexture;
    this.applyEnvironment();
    this.applyTransparency();
    if (this.split.enabled && !scene.compare) this.setSplit(false);
    this.resetView();
    this.requestRender();
    return true;
  }

  /**
   * @param {ActorDef} def
   * @param {Uint8Array} bytes a VTK XML PolyData file
   * @param {Textures} textures
   */
  buildActor(def, bytes, textures) {
    const { vtk } = this;
    const { reader, chars } = polyDataFromVTP(vtk, this.session, bytes);
    reader.update();
    const polydata = vtk.vtkPolyData();
    polydata.deepCopy(reader.getOutput());
    reader.$delete();
    chars.$delete();
    const mapper = vtk.vtkPolyDataMapper();
    mapper.setInputData(polydata);
    if (def.scalars) {
      mapper.setColorModeToDirectScalars();
      mapper.scalarVisibilityOn();
    } else {
      mapper.scalarVisibilityOff();
    }
    const actor = vtk.vtkActor();
    actor.setMapper(mapper);
    this.applyMaterial(actor, def.material || {});
    const property = actor.getProperty();
    if (textures?.baseColor) property.setBaseColorTexture(textures.baseColor);
    if (textures?.orm) property.setORMTexture(textures.orm);
    if (textures?.normal) property.setNormalTexture(textures.normal);
    if (def.visible === false) actor.visibilityOff();
    for (const renderer of this.renderers) renderer.addActor(actor);
    this.objects.push(actor, mapper, polydata);
    return actor;
  }

  /**
   * @param {vtkActor} actor
   * @param {Partial<Material>} material
   */
  applyMaterial(actor, material) {
    const property = actor.getProperty();
    property.setInterpolation(INTERPOLATION[material.interpolation || 'pbr']);
    if (material.color) property.setColor(...material.color);
    for (const [key, setter] of SCALAR_SETTERS) {
      if (material[key] !== undefined && material[key] !== null) property[setter](material[key]);
    }
    if (material.coatColor) property.setCoatColor(...material.coatColor);
    if (material.backfaceCulling !== undefined) property.setBackfaceCulling(material.backfaceCulling ? 1 : 0);
  }

  clearScene() {
    for (const renderer of [this.main, this.compare].filter(Boolean)) {
      renderer.removeAllViewProps();
      renderer.removeAllLights();
    }
    for (const object of this.objects) object.$delete();
    for (const light of this.lights) light.$delete();
    this.skybox?.$delete();
    for (const prop of this.volumes.values()) prop.delete();
    this.volumes.clear();
    this.objects = [];
    this.lights = [];
    this.actors.clear();
    this.skybox = null;
  }

  applyLights(name) {
    const rig = LIGHT_RIGS[name] || LIGHT_RIGS.pbr;
    for (const renderer of [this.main, this.compare].filter(Boolean)) renderer.removeAllLights();
    for (const light of this.lights) light.$delete();
    this.lights = rig.lights.map(([position, color, intensity]) => {
      const light = this.vtk.vtkLight();
      if (rig.type === 'camera') light.setLightTypeToCameraLight();
      else light.setLightTypeToSceneLight();
      light.setPosition(...position);
      light.setFocalPoint(0, 0, 0);
      light.setColor(...color);
      light.setIntensity(intensity);
      return light;
    });
    this.lightRig = name;
    for (const renderer of this.renderers) for (const light of this.lights) renderer.addLight(light);
  }

  // Points a fixed rig from the frame of the camera, which is at the opening view when this is
  // called. The key light, the first of the rig, is turned about the up axis by `keyLight`.
  placeLights() {
    const rig = LIGHT_RIGS[this.lightRig];
    if (rig?.type !== 'fixed') return;
    const camera = this.main.getActiveCamera();
    const focal = camera.getFocalPoint();
    const back = camera.getPosition().map((x, i) => x - focal[i]);
    const distance = Math.hypot(...back);
    for (let i = 0; i < 3; i += 1) back[i] /= distance;
    const up = camera.getViewUp();
    const right = [up[1] * back[2] - up[2] * back[1], up[2] * back[0] - up[0] * back[2], up[0] * back[1] - up[1] * back[0]];
    this.lightFrame = { focal, right, up, back, distance };
    this.aimLights();
  }

  aimLights() {
    const frame = this.lightFrame;
    const rig = LIGHT_RIGS[this.lightRig];
    if (!frame || rig?.type !== 'fixed') return;
    const turn = (this.keyLight * Math.PI) / 180;
    rig.lights.forEach(([[x, y, z]], index) => {
      const a = index === 0 ? turn : 0;
      const local = [x * Math.cos(a) + z * Math.sin(a), y, z * Math.cos(a) - x * Math.sin(a)];
      const position = frame.focal.map((f, i) => f + frame.distance * (local[0] * frame.right[i] + local[1] * frame.up[i] + local[2] * frame.back[i]));
      this.lights[index].setFocalPoint(.../** @type {Vec3} */ (frame.focal));
      this.lights[index].setPosition(.../** @type {Vec3} */ (position));
    });
  }

  /** @param {number} degrees */
  setKeyLight(degrees) {
    this.keyLight = degrees;
    this.aimLights();
    this.requestRender();
  }

  applyEnvironment() {
    const scene = this.scene;
    const useIBL = !!this.environmentTextureObject && this.state.shading !== 'phong';
    for (const renderer of this.renderers) {
      if (useIBL) {
        renderer.setEnvironmentTexture(this.environmentTextureObject, false);
        renderer.setEnvironmentUp(...(scene.environmentUp || AXES.y));
        renderer.setEnvironmentRight(...(scene.environmentRight || AXES.x));
        renderer.useImageBasedLightingOn();
        renderer.useSphericalHarmonicsOn();
      } else {
        renderer.useImageBasedLightingOff();
      }
    }
    this.applyBackdrop();
  }

  applyBackdrop() {
    const show = this.state.backdrop && this.backdropTextureObject && this.state.shading !== 'phong';
    if (this.skybox) {
      for (const renderer of [this.main, this.compare].filter(Boolean)) renderer.removeActor(this.skybox);
      this.skybox.$delete();
      this.skybox = null;
    }
    if (!show) return;
    const skybox = this.vtk.vtkSkybox();
    skybox.setProjectionToSphere();
    skybox.setTexture(this.backdropTextureObject);
    skybox.gammaCorrectOn();
    for (const renderer of this.renderers) renderer.addActor(skybox);
    this.skybox = skybox;
  }

  applyTransparency() {
    if (this.webgpu) {
      const [main, compare] = /** @type {vtkWebGPURenderer[]} */ ([this.main, this.compare]);
      main.setUseDeepFramebufferTransparency(this.split.enabled ? false : this.state.deepFramebuffer);
      if (this.split.enabled) compare.setUseDeepFramebufferTransparency(true);
    } else {
      // WebGL 2 has no built-in depth peeling in VTK, so the fallback uses weighted OIT.
      this.main.setUseOIT(this.split.enabled ? false : this.state.deepFramebuffer);
      if (this.split.enabled) this.compare.setUseOIT(true);
    }
  }

  setSplit(enabled, position = this.split.position) {
    if (enabled === this.split.enabled && position === this.split.position) return;
    if (enabled === this.split.enabled) {
      this.setSplitPosition(position);
      return;
    }
    const { vtk } = this;
    if (enabled && !this.compare) {
      this.compare = this.makeRenderer();
      this.compareCamera = vtk.vtkCamera();
      this.compare.setActiveCamera(this.compareCamera);
      this.observeCamera(this.compareCamera);
    }
    const was = this.split.enabled;
    this.split.enabled = enabled;
    this.split.position = Math.min(0.97, Math.max(0.03, position));
    if (enabled && !was) {
      for (const { actor } of this.actors.values()) this.compare.addActor(actor);
      for (const light of this.lights) this.compare.addLight(light);
      if (!this.compareAttached) {
        this.renderWindow.addRenderer(this.compare);
        this.compareAttached = true;
      }
      this.compare.drawOn();
      this.applyEnvironment();
      this.applyTransparency();
      this.copyCamera(this.mainCamera, this.compareCamera);
    } else if (!enabled && was) {
      // Removing a WebGPU renderer releases its resources synchronously, which cannot
      // suspend outside a promising call, so the comparison renderer stays attached.
      this.compare.removeAllViewProps();
      this.compare.removeAllLights();
      this.compare.drawOff();
      this.applyTransparency();
    }
    this.layoutSplit();
    this.requestRender();
  }

  layoutSplit() {
    const s = this.split.position;
    const [ox, oy] = this.framing.offset;
    const mainCamera = this.main.getActiveCamera();
    this.syncing = true;
    try {
      if (!this.split.enabled) {
        this.main.setViewport(0, 0, 1, 1);
        mainCamera.setWindowCenter(-ox, -oy);
        return;
      }
      this.main.setViewport(0, 0, s, 1);
      this.compare.setViewport(s, 0, 1, 1);
      mainCamera.setWindowCenter((s - 1 - ox) / s, -oy);
      this.compareCamera.setWindowCenter((s - ox) / (1 - s), -oy);
    } finally {
      this.syncing = false;
    }
  }

  setFrame(offset, fit) {
    this.framing = { offset, fit };
    this.layoutSplit();
    this.requestRender();
  }

  setSplitPosition(position) {
    this.split.position = Math.min(0.97, Math.max(0.03, position));
    if (this.split.enabled) {
      this.layoutSplit();
      this.requestRender();
    }
  }

  resetView() {
    const camera = this.main.getActiveCamera();
    const settings = this.scene.camera || {};
    const split = this.split.enabled;
    this.main.setViewport(0, 0, 1, 1);
    camera.setWindowCenter(0, 0);
    if (this.skybox) this.main.removeActor(this.skybox);
    camera.setFocalPoint(0, 0, 0);
    camera.setPosition(...(settings.direction || AXES.z));
    camera.setViewUp(...(settings.up || AXES.y));
    camera.setViewAngle(settings.viewAngle || 30);
    this.main.resetCamera();
    camera.zoom((settings.zoom || 1) * this.framing.fit);
    this.main.resetCameraClippingRange();
    if (this.skybox) this.main.addActor(this.skybox);
    this.placeLights();
    this.layoutSplit();
    if (split) this.copyCamera(camera, this.compareCamera);
    this.requestRender();
  }

  /**
   * @param {string[] | '*' | undefined} ids
   * @param {(entry: ActorEntry) => void} callback
   */
  forEachActor(ids, callback) {
    const list = ids === '*' || !ids ? [...this.actors.values()] : ids.map((id) => this.actors.get(id)).filter(Boolean);
    for (const entry of list) callback(entry);
  }

  /**
   * @param {string[] | '*'} ids
   * @param {keyof Material} key
   * @param {number} value
   */
  setMaterial(ids, key, value) {
    const setter = SCALAR_SETTERS.find(([name]) => name === key)?.[1];
    if (!setter) throw new Error(`Unknown material property ${key}`);
    this.forEachActor(ids, ({ actor }) => actor.getProperty()[setter](value));
    this.requestRender();
  }

  setVisible(ids, visible) {
    this.forEachActor(ids, ({ actor }) => (visible ? actor.visibilityOn() : actor.visibilityOff()));
    this.requestRender();
  }

  /**
   * @param {string[] | '*'} ids
   * @param {boolean} enabled
   * @param {Partial<Material>} [material]
   */
  setScalars(ids, enabled, material) {
    this.forEachActor(ids, ({ actor, def }) => {
      const mapper = actor.getMapper();
      if (enabled) mapper.scalarVisibilityOn();
      else mapper.scalarVisibilityOff();
      this.applyMaterial(actor, { ...def.material, ...(enabled ? material : {}) });
    });
    this.requestRender();
  }

  setOverride(ids, enabled, override) {
    this.forEachActor(ids, ({ actor, def, textures }) => {
      const property = actor.getProperty();
      property.removeAllTextures();
      if (enabled) {
        this.applyMaterial(actor, { ...def.material, ...override });
        if (override.keepNormal && textures?.normal) property.setNormalTexture(textures.normal);
      } else {
        this.applyMaterial(actor, def.material);
        if (textures?.baseColor) property.setBaseColorTexture(textures.baseColor);
        if (textures?.orm) property.setORMTexture(textures.orm);
        if (textures?.normal) property.setNormalTexture(textures.normal);
      }
    });
    this.requestRender();
  }

  /**
   * @param {Control} control
   * @param {number | boolean | string} value
   */
  setVolumeControl(control, value) {
    const props = (control.volumes || [...this.volumes.keys()]).map((id) => this.volumes.get(id)).filter(Boolean);
    // Sliders pass numbers, toggles booleans and selects the value of an option.
    const number = Number(value);
    const on = Boolean(value);
    for (const prop of props) {
      switch (control.bind) {
        case 'peakOpacity': prop.setPeakOpacity(number); break;
        case 'scattering': prop.setScattering(number); break;
        case 'preset': prop.setPreset(String(value)); break;
        case 'opacityShift': prop.setOpacityAdjust({ shift: number }); break;
        case 'maskBlend': prop.mapper.setMaskBlendFactor(number); break;
        case 'clip': prop.setClip(number); break;
        case 'shade': prop.property.setShade(on ? 1 : 0); break;
        case 'transfer2D': prop.set2D(on); break;
        case 'tableCenter': prop.updateTable({ center: number }); break;
        case 'tableCutoff': prop.updateTable({ cutoff: number }); break;
        default: break;
      }
    }
    if (control.bind === 'order') this.setVolumeOrder(on);
    if (control.bind === 'keyLight') this.setKeyLight(number);
    this.requestRender();
  }

  // Adds the volumes to the renderer again in the opposite order. The WebGPU mapper samples
  // overlapping volumes together along each ray, so the picture should not change.
  setVolumeOrder(reversed) {
    const props = [...this.volumes.values()];
    for (const prop of props) this.main.removeVolume(prop.volume);
    for (const prop of reversed ? props.reverse() : props) this.main.addVolume(prop.volume);
  }

  async setEnvironment(key) {
    const token = this.loadToken;
    const texture = await this.environmentTexture(key);
    const backdropKey = this.environmentInfo[key]?.backdrop;
    const backdrop = backdropKey ? await this.environmentTexture(backdropKey, true) : null;
    if (token !== this.loadToken) return;
    await this.idle();
    this.state.environment = key;
    this.environmentTextureObject = texture;
    this.backdropTextureObject = backdrop;
    this.applyEnvironment();
    this.requestRender();
  }

  setBackdrop(enabled) {
    this.state.backdrop = enabled;
    this.applyBackdrop();
    this.requestRender();
  }

  setDeepFramebuffer(enabled) {
    this.state.deepFramebuffer = enabled;
    this.applyTransparency();
    this.requestRender();
  }

  setDebugView(mode) {
    if (!this.webgpu) return;
    const renderers = /** @type {vtkWebGPURenderer[]} */ ([this.main, this.compare].filter(Boolean));
    for (const renderer of renderers) renderer.setPBRDebugView(Number(mode));
    this.requestRender();
  }

  setShading(mode) {
    this.state.shading = mode;
    for (const { actor, def } of this.actors.values()) {
      const material = mode === 'phong'
        ? { ...def.material, interpolation: /** @type {const} */ ('phong'), ...(this.scene.phong || {}) }
        : { ...def.material, ...(mode === 'pbr' ? this.scene.pbr || {} : {}) };
      this.applyMaterial(actor, material);
    }
    this.applyLights(mode === 'phong' ? 'scan' : this.scene.lights || 'pbr');
    this.applyEnvironment();
    this.requestRender();
  }
}

