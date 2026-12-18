import { detectSupport, loadRuntime } from './runtime.js';
import { Viewer } from './viewer.js';

/** @typedef {import('./config').Scene} Scene */
/** @typedef {import('./config').Control} Control */

/**
 * The first element that matches, typed as the caller declares it (an HTMLElement by default).
 * @template {Element} [T=HTMLElement]
 * @param {string} selector
 * @param {ParentNode} [root]
 * @returns {T}
 */
const $ = (selector, root = document) => /** @type {T} */ (root.querySelector(selector));
const base = new URL('./', document.baseURI);
const liveBase = new URL('live/', base);

const ui = {
  hero: $('#live'),
  stage: $('#stage'),
  canvas: /** @type {HTMLCanvasElement} */ ($('#vtk-canvas')),
  poster: /** @type {HTMLImageElement} */ ($('#poster')),
  rail: $('#rail'),
  panel: $('.panel'),
  controls: $('#controls'),
  sceneKicker: $('#scene-kicker'),
  sceneTitle: $('#scene-title'),
  sceneSummary: $('#scene-summary'),
  sceneCredit: $('#scene-credit'),
  sceneMeta: $('#scene-meta'),
  status: $('#status'),
  statusText: $('#status-text'),
  loader: $('#loader'),
  loaderRing: $('#loader-ring'),
  loaderLabel: $('#loader-label'),
  loaderDetail: $('#loader-detail'),
  loaderAction: $('#loader-action'),
  split: $('#split'),
  splitHandle: $('#split-handle'),
  toast: $('#toast'),
  orbit: $('#tool-orbit'),
  backdrop: $('#tool-backdrop'),
  reset: $('#tool-reset'),
  fullscreen: $('#tool-fullscreen'),
};

const state = {
  /** @type {import('./config').Config} */
  config: null,
  manifest: null,
  /** @type {Awaited<ReturnType<typeof detectSupport>>} */
  support: null,
  /** @type {import('./runtime.js').Runtime} */
  context: null,
  /** @type {Viewer} */
  viewer: null,
  /** @type {import('./config').Scene} */
  scene: null,
  focused: false,
  fps: 0,
  starting: null,
};

const formatMB = (bytes) => `${(bytes / 1e6).toFixed(bytes < 1e7 ? 1 : 0)} MB`;
const formatCount = (n) => (n >= 1e6 ? `${(n / 1e6).toFixed(2)} M` : `${Math.round(n / 1e3)} k`);

/**
 * @param {boolean} visible
 * @param {object} [options] what to change; labels left out keep their text
 * @param {string} [options.label]
 * @param {string} [options.detail]
 * @param {number | null} [options.fraction] progress in [0, 1], or null for an indeterminate ring
 * @param {{ label: string, onClick: () => void } | null} [options.action]
 */
function setLoader(visible, { label, detail, fraction = null, action = null } = {}) {
  ui.loader.hidden = !visible;
  if (!visible) return;
  if (label !== undefined) ui.loaderLabel.textContent = label;
  if (detail !== undefined) ui.loaderDetail.textContent = detail;
  ui.loader.classList.toggle('indeterminate', fraction === null);
  const circumference = 2 * Math.PI * 26;
  ui.loaderRing.style.strokeDasharray = `${circumference}`;
  ui.loaderRing.style.strokeDashoffset = `${circumference * (1 - (fraction ?? 0.25))}`;
  ui.loaderAction.hidden = !action;
  if (action) {
    ui.loaderAction.textContent = action.label;
    ui.loaderAction.onclick = action.onClick;
  }
}

let toastTimer = 0;
function toast(message) {
  ui.toast.textContent = message;
  ui.toast.classList.add('visible');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => ui.toast.classList.remove('visible'), 2600);
}

function setStatus(kind, text) {
  ui.status.dataset.kind = kind;
  ui.statusText.textContent = text;
}

function updateStatus() {
  const { context, scene, viewer } = state;
  if (!context || !scene || !viewer) return;
  const backend = context.backend === 'webgpu' ? 'WebGPU' : 'WebGL 2';
  const parts = [`${backend} · VTK ${context.version || state.config.runtime.vtk}`, sceneSize(scene)];
  if (state.fps > 0.5) parts.push(`${Math.round(state.fps)} fps`);
  setStatus(context.backend === 'webgpu' ? 'live' : 'fallback', parts.join(' · '));
}

/**
 * @param {Scene} scene
 * @param {boolean} blurred
 */
function showPoster(scene, blurred) {
  const src = new URL(`posters/${scene.id}.jpg`, liveBase).href;
  if (ui.poster.dataset.scene !== scene.id) {
    ui.poster.src = src;
    ui.poster.dataset.scene = scene.id;
  }
  ui.hero.dataset.view = blurred ? 'loading' : 'poster';
}

/** @param {Scene} scene */
function renderSceneCopy(scene) {
  ui.sceneKicker.textContent = scene.kicker;
  ui.sceneTitle.textContent = scene.title;
  ui.sceneSummary.textContent = scene.summary;
  ui.sceneCredit.textContent = scene.credit;
  ui.sceneMeta.textContent = state.manifest ? `${sceneSize(scene)} · ${formatMB(countBytes(scene))} of scene data` : '';
}

/** @param {Scene} scene */
function sceneMeshes(scene) {
  if (scene.parts) return state.manifest.scenes[scene.parts].parts.map((p) => p.mesh);
  return (scene.actors || []).map((a) => a.mesh);
}

/** @param {Scene} scene */
function sceneVolumes(scene) {
  return [...new Set((scene.volumes || []).flatMap((v) => [v.volume, v.mask].filter(Boolean)))];
}

/** @param {Scene} scene */
function countVoxels(scene) {
  return (scene.volumes || []).reduce((sum, v) => sum + state.manifest.volumes[v.volume].dimensions.reduce((a, b) => a * b, 1), 0);
}

// Volume scenes are described by their voxels, even when they also hold a surface.
/** @param {Scene} scene */
function sceneSize(scene) {
  return scene.volumes ? `${formatCount(countVoxels(scene))} voxels` : `${formatCount(countTriangles(scene))} triangles`;
}

/** @param {Scene} scene */
function countTriangles(scene) {
  return sceneMeshes(scene).reduce((sum, mesh) => sum + (state.manifest.meshes[mesh]?.triangles || 0), 0);
}

/** @param {Scene} scene */
function countBytes(scene) {
  let bytes = sceneMeshes(scene).reduce((sum, mesh) => sum + (state.manifest.meshes[mesh]?.bytes || 0), 0);
  for (const key of sceneVolumes(scene)) bytes += state.manifest.volumes[key].bytes;
  if (scene.parts) {
    const keys = new Set();
    for (const part of state.manifest.scenes[scene.parts].parts) for (const k of ['baseColor', 'orm', 'normal']) if (part[k]) keys.add(part[k]);
    for (const key of keys) bytes += state.manifest.textures[key].bytes;
  }
  return bytes;
}

function buildRail() {
  ui.rail.replaceChildren();
  for (const scene of state.config.scenes) {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'rail-card';
    button.dataset.scene = scene.id;
    button.innerHTML = `<img alt="" loading="lazy" src="${new URL(`posters/${scene.id}-thumb.jpg`, liveBase).href}"><span class="rail-text"><span class="rail-title"></span><span class="rail-kicker"></span></span>`;
    $('.rail-title', button).textContent = scene.title;
    $('.rail-kicker', button).textContent = scene.kicker;
    button.addEventListener('click', () => selectScene(scene.id));
    ui.rail.append(button);
  }
}

function markRail(id) {
  for (const card of /** @type {HTMLCollectionOf<HTMLElement>} */ (ui.rail.children)) {
    const active = card.dataset.scene === id;
    card.classList.toggle('active', active);
    card.setAttribute('aria-current', active ? 'true' : 'false');
    if (active) card.scrollIntoView({ block: 'nearest', inline: 'nearest', behavior: 'smooth' });
  }
}

/**
 * @param {Scene} scene
 * @param {number} index
 */
function controlId(scene, index) {
  return `ctl-${scene.id}-${index}`;
}

/** @param {Scene} scene */
function buildControls(scene) {
  ui.controls.replaceChildren();
  const webgpu = state.context?.backend !== 'webgl';
  scene.controls.forEach((control, index) => {
    if (control.webgpuOnly && !webgpu) return;
    const row = document.createElement('div');
    row.className = `control control-${control.type}`;
    const id = controlId(scene, index);
    let label = control.label;
    if (control.webgpuLabel && !webgpu) label = 'Weighted OIT';
    if (control.type === 'slider') {
      row.innerHTML = `<label for="${id}"><span></span><output for="${id}"></output></label><input id="${id}" type="range">`;
      $('span', row).textContent = label;
      /** @type {HTMLInputElement} */
      const input = $('input', row);
      const output = $('output', row);
      Object.assign(input, { min: control.min, max: control.max, step: control.step, value: control.value });
      // As many decimals as the step has, so a slider in whole Hounsfield units reads "150".
      const decimals = (String(control.step).split('.')[1] || '').length;
      const paint = () => {
        const t = (Number(input.value) - control.min) / (control.max - control.min);
        input.style.setProperty('--fill', `${(t * 100).toFixed(1)}%`);
        output.textContent = Number(input.value).toFixed(decimals);
      };
      paint();
      input.addEventListener('input', () => {
        paint();
        if (control.bind === 'material') state.viewer?.setMaterial(control.actors, control.property, Number(input.value));
        else state.viewer?.setVolumeControl(control, Number(input.value));
      });
    } else if (control.type === 'toggle') {
      row.innerHTML = `<label class="switch" for="${id}"><span></span><input id="${id}" type="checkbox" role="switch"><i aria-hidden="true"></i></label>`;
      $('span', row).textContent = label;
      /** @type {HTMLInputElement} */
      const input = $('input', row);
      input.checked = !!control.value;
      input.addEventListener('change', () => applyToggle(control, input.checked));
    } else if (control.type === 'select') {
      const options = control.bind === 'environment'
        ? Object.entries(state.config.environments).map(([value, env]) => [env.label, value])
        : control.options;
      row.innerHTML = `<span class="control-label"></span><div class="segmented" role="radiogroup"></div>`;
      $('.control-label', row).textContent = label;
      const group = $('.segmented', row);
      group.setAttribute('aria-label', label);
      if (options.length > 4) group.classList.add('wrap');
      for (const [text, value] of options) {
        const button = document.createElement('button');
        button.type = 'button';
        button.role = 'radio';
        button.textContent = text;
        button.dataset.value = String(value);
        button.setAttribute('aria-checked', String(String(value) === String(control.value)));
        button.addEventListener('click', () => {
          for (const b of group.children) b.setAttribute('aria-checked', String(b === button));
          applySelect(control, value);
        });
        group.append(button);
      }
    }
    ui.controls.append(row);
  });
  ui.backdrop.hidden = !scene.environment;
  ui.backdrop.setAttribute('aria-pressed', String(!!scene.backdrop));
}

/**
 * @param {Control} control
 * @param {boolean} value
 */
function applyToggle(control, value) {
  const viewer = state.viewer;
  if (!viewer) return;
  switch (control.bind) {
    case 'deepFramebuffer': viewer.setDeepFramebuffer(value); break;
    case 'visible': viewer.setVisible(control.actors, value); break;
    case 'scalars': viewer.setScalars(control.actors, value, control.material); break;
    case 'override': viewer.setOverride(control.actors, value, control.override); break;
    case 'split': setSplit(value); break;
    default: viewer.setVolumeControl(control, value); break;
  }
}

/**
 * @param {Control} control
 * @param {string | number} value
 */
function applySelect(control, value) {
  const viewer = state.viewer;
  if (!viewer) return;
  switch (control.bind) {
    case 'environment': {
      const label = state.config.environments[value]?.label || value;
      const slow = setTimeout(() => toast(`Loading ${label}`), 250);
      viewer.setEnvironment(value).finally(() => clearTimeout(slow));
      break;
    }
    case 'debugView': viewer.setDebugView(value); break;
    case 'shading': viewer.setShading(value); break;
    default: viewer.setVolumeControl(control, value); break;
  }
}

function setSplit(enabled, initial = false) {
  const position = initial ? 0.5 + state.viewer.framing.offset[0] / 2 : state.viewer.split.position;
  state.viewer.setSplit(enabled, position);
  ui.split.hidden = !enabled;
  ui.split.style.setProperty('--split', `${state.viewer.split.position * 100}%`);
  const webgpu = state.context.backend === 'webgpu';
  $('.split-tag.right', ui.split).textContent = webgpu ? 'Deep framebuffer' : 'Weighted OIT';
}

// Why the running VTK.wasm cannot draw a scene, or null when it can.
/** @param {Scene} scene */
function unsupported(scene) {
  if (!scene.volumes || !state.viewer) return null;
  if (!state.viewer.volumeSupport) return 'This VTK.wasm build has no WebGPU volume mapper, so the scene is shown as a still.';
  return null;
}

async function selectScene(id, { initial = false } = {}) {
  const scene = state.config.scenes.find((s) => s.id === id) || state.config.scenes[0];
  state.scene = scene;
  markRail(scene.id);
  renderSceneCopy(scene);
  if (!initial) history.replaceState(null, '', `#live/${scene.id}`);
  if (!state.viewer) {
    showPoster(scene, false);
    return;
  }
  const reason = unsupported(scene);
  if (reason) {
    ui.controls.replaceChildren();
    ui.split.hidden = true;
    showPoster(scene, false);
    setLoader(true, { label: 'Shown as a still', detail: reason, fraction: 1 });
    ui.hero.dataset.view = 'poster';
    return;
  }
  showPoster(scene, true);
  buildControls(scene);
  ui.split.hidden = true;
  const bytes = countBytes(scene);
  setLoader(true, { label: `Loading ${scene.title.toLowerCase()}`, detail: `${formatMB(bytes)} of ${scene.volumes ? 'volumes' : 'meshes and textures'}`, fraction: 0 });
  state.viewer.downloads.onProgress = (received, total) => {
    setLoader(true, { detail: `${formatMB(received)} of ${formatMB(Math.max(total, bytes))}`, fraction: Math.min(1, received / Math.max(total, bytes, 1)) });
  };
  try {
    const loaded = await state.viewer.loadScene(scene);
    if (!loaded || state.scene !== scene) return;
    setLoader(true, { label: 'Building on the GPU', detail: 'Uploading buffers and prefiltering the environment', fraction: null });
    if (scene.compare) setSplit(true, true);
    syncToolState();
    await state.viewer.idle();
    await new Promise((resolve) => setTimeout(resolve, 60));
    await state.viewer.idle();
    state.viewer.downloads.onProgress = null;
    setLoader(false);
    ui.hero.dataset.view = 'live';
    updateStatus();
  } catch (error) {
    console.error(error);
    setLoader(true, { label: 'This scene could not be loaded', detail: String(error.message || error), fraction: 1 });
  }
}

function freeFrame() {
  const stage = ui.stage.getBoundingClientRect();
  if (!stage.width || !stage.height || getComputedStyle(ui.panel).position !== 'absolute') return { offset: [0, 0], fit: 1 };
  const panel = ui.panel.getBoundingClientRect();
  const rail = ui.rail.getBoundingClientRect();
  const copy = Math.max($('.hero-copy').getBoundingClientRect().right, $('.scene-copy').getBoundingClientRect().right);
  const left = Math.min(copy, stage.left + stage.width * 0.36);
  const right = panel.left;
  const top = stage.top + 56;
  const bottom = rail.top;
  const cx = (left + right) / 2 - (stage.left + stage.width / 2);
  const cy = (top + bottom) / 2 - (stage.top + stage.height / 2);
  const fit = Math.max(0.6, Math.min(1, (bottom - top) / stage.height, ((right - left) / stage.height) * 1.15));
  return { offset: [(2 * cx) / stage.width, (-2 * cy) / stage.height], fit };
}

function updateFrame() {
  if (!state.viewer) return;
  const { offset, fit } = freeFrame();
  state.viewer.setFrame(offset, fit);
}

function syncToolState() {
  ui.orbit.setAttribute('aria-pressed', String(state.viewer.orbit.enabled));
  ui.backdrop.setAttribute('aria-pressed', String(!!state.viewer.state.backdrop));
}

async function start() {
  if (state.starting) return state.starting;
  state.starting = (async () => {
    const { runtime } = state.config;
    const backend = state.support.backend;
    setStatus('loading', 'Starting VTK.wasm');
    setLoader(true, { label: 'Downloading VTK.wasm', detail: `${formatMB(runtime.bundleBytes)}, kept in the browser cache afterwards`, fraction: 0 });
    showPoster(state.scene, true);
    try {
      state.context = await loadRuntime({
        loader: new URL(runtime.loader, base).href,
        bundle: new URL(runtime.bundle, base).href,
        bundleBytes: runtime.bundleBytes,
        backend,
        onStage: (stage, received, total, cached) => {
          if (stage === 'download') {
            setLoader(true, {
              label: cached ? 'VTK.wasm from cache' : 'Downloading VTK.wasm',
              detail: cached ? formatMB(runtime.bundleBytes) : `${formatMB(received)} of ${formatMB(total)}`,
              fraction: total ? received / total : 0,
            });
          } else if (stage === 'compile') {
            setLoader(true, { label: 'Compiling WebAssembly', detail: `VTK ${runtime.vtk}, ${backend === 'webgpu' ? 'WebGPU' : 'WebGL 2'} backend`, fraction: null });
          }
        },
      });
      state.viewer = new Viewer({
        context: state.context,
        canvas: ui.canvas,
        manifest: state.manifest,
        environments: state.config.environments,
        base: liveBase,
        floatTextures: state.support.filterableFloat,
        onFrame: ({ fps }) => {
          state.fps = fps;
          scheduleStatus();
        },
      });
      await state.viewer.init();
      state.viewer.framing = freeFrame();
      window.addEventListener('resize', () => {
        clearTimeout(state.resizeTimer);
        state.resizeTimer = setTimeout(updateFrame, 120);
      });
      if (matchMedia('(prefers-reduced-motion: reduce)').matches) state.viewer.setOrbit(false);
      if (backend !== 'webgpu') toast('WebGPU is not available here, so VTK.wasm is drawing with WebGL 2. The deep framebuffer and debug views need WebGPU.');
      await selectScene(state.scene.id, { initial: true });
    } catch (error) {
      console.error(error);
      setStatus('error', 'Live viewer unavailable');
      setLoader(true, { label: 'The live viewer could not start', detail: String(error.message || error), fraction: 1 });
      ui.hero.dataset.view = 'poster';
    }
  })();
  return state.starting;
}

let statusFrame = 0;
function scheduleStatus() {
  if (statusFrame) return;
  statusFrame = setTimeout(() => {
    statusFrame = 0;
    updateStatus();
  }, 500);
}

function installInteraction() {
  const stage = ui.stage;
  stage.addEventListener('wheel', (event) => {
    if (state.focused || event.ctrlKey || event.metaKey) {
      stopOrbit();
      return;
    }
    event.stopPropagation();
    toast('Click the view to zoom with the scroll wheel, or hold Ctrl or ⌘');
  }, { capture: true });
  stage.addEventListener('pointerdown', () => {
    state.focused = true;
    ui.hero.classList.add('focused');
    state.viewer?.setInteracting(true);
    stopOrbit();
  }, { capture: true });
  window.addEventListener('pointerup', () => state.viewer?.setInteracting(false));
  window.addEventListener('pointercancel', () => state.viewer?.setInteracting(false));
  // Plain left-button drags rotate here rather than in VTK's trackball style, which scales
  // horizontal motion by the full canvas width and only hears mousemove over the canvas itself,
  // so drags crossing the captions or the panel stalled. Cancelling pointerdown suppresses the
  // mouse events VTK listens for; pans, spins, zooms and touch still go to VTK.
  let drag = null;
  ui.canvas.addEventListener('pointerdown', (event) => {
    if (!state.viewer || event.pointerType === 'touch' || event.button !== 0) return;
    if (event.shiftKey || event.ctrlKey || event.metaKey || event.altKey) return;
    event.preventDefault();
    ui.canvas.setPointerCapture(event.pointerId);
    drag = { id: event.pointerId, x: event.clientX, y: event.clientY };
  });
  ui.canvas.addEventListener('pointermove', (event) => {
    if (!drag || event.pointerId !== drag.id) return;
    const dx = event.clientX - drag.x;
    const dy = event.clientY - drag.y;
    drag.x = event.clientX;
    drag.y = event.clientY;
    if (dx || dy) state.viewer.rotate(dx, dy);
  });
  const endDrag = (event) => {
    if (drag?.id === event.pointerId) drag = null;
  };
  ui.canvas.addEventListener('pointerup', endDrag);
  ui.canvas.addEventListener('pointercancel', endDrag);
  ui.hero.addEventListener('pointerleave', () => {
    state.focused = false;
    ui.hero.classList.remove('focused');
  });
  stage.addEventListener('keydown', (event) => {
    if (['e', 'q', 'E', 'Q', '3'].includes(event.key)) event.stopPropagation();
  }, { capture: true });
  window.addEventListener('keydown', (event) => {
    if (event.key === 'Escape') {
      state.focused = false;
      ui.hero.classList.remove('focused');
    }
    if (/** @type {Element} */ (event.target).closest?.('input, textarea, select, dialog')) return;
    if (!['ArrowLeft', 'ArrowRight'].includes(event.key)) return;
    const rect = ui.hero.getBoundingClientRect();
    if (rect.bottom < window.innerHeight * 0.4) return;
    const scenes = state.config.scenes;
    const index = scenes.indexOf(state.scene);
    const next = scenes[(index + (event.key === 'ArrowRight' ? 1 : scenes.length - 1)) % scenes.length];
    selectScene(next.id);
  });
  let dragging = false;
  ui.splitHandle.addEventListener('pointerdown', (event) => {
    dragging = true;
    ui.splitHandle.setPointerCapture(event.pointerId);
    event.stopPropagation();
    stopOrbit();
  });
  ui.splitHandle.addEventListener('pointermove', (event) => {
    if (!dragging || !state.viewer) return;
    const rect = ui.stage.getBoundingClientRect();
    const t = Math.min(0.97, Math.max(0.03, (event.clientX - rect.left) / rect.width));
    ui.split.style.setProperty('--split', `${t * 100}%`);
    state.viewer.setSplitPosition(t);
  });
  ui.splitHandle.addEventListener('pointerup', () => { dragging = false; });
  ui.splitHandle.addEventListener('keydown', (event) => {
    if (!state.viewer || !['ArrowLeft', 'ArrowRight'].includes(event.key)) return;
    event.preventDefault();
    event.stopPropagation();
    const t = state.viewer.split.position + (event.key === 'ArrowRight' ? 0.03 : -0.03);
    state.viewer.setSplitPosition(t);
    ui.split.style.setProperty('--split', `${state.viewer.split.position * 100}%`);
  });
  ui.orbit.addEventListener('click', () => {
    if (!state.viewer) return;
    state.viewer.setOrbit(!state.viewer.orbit.enabled);
    syncToolState();
  });
  ui.backdrop.addEventListener('click', () => {
    if (!state.viewer) return;
    state.viewer.setBackdrop(!state.viewer.state.backdrop);
    syncToolState();
  });
  ui.reset.addEventListener('click', () => state.viewer?.resetView());
  ui.fullscreen.addEventListener('click', () => {
    if (document.fullscreenElement) document.exitFullscreen();
    else ui.hero.requestFullscreen?.();
  });
  document.addEventListener('visibilitychange', () => state.viewer?.scheduleFrame());
  window.addEventListener('hashchange', () => {
    if (!location.hash.startsWith('#live/')) return;
    const id = location.hash.slice(6);
    if (state.config.scenes.some((s) => s.id === id) && id !== state.scene?.id) selectScene(id, { initial: true });
    ui.hero.scrollIntoView({ behavior: 'smooth' });
  });
}

function stopOrbit() {
  if (state.viewer?.orbit.enabled) {
    state.viewer.setOrbit(false);
    syncToolState();
  }
}

function installLightbox() {
  /** @type {HTMLDialogElement} */
  const dialog = $('#lightbox');
  if (!dialog) return;
  const figures = [...document.querySelectorAll('.gallery figure')];
  /** @type {HTMLImageElement} */
  const image = $('img', dialog);
  const caption = $('.lightbox-caption', dialog);
  /** @type {HTMLAnchorElement} */
  const link = $('.lightbox-full', dialog);
  let index = 0;
  const show = (i) => {
    index = (i + figures.length) % figures.length;
    const figure = figures[index];
    /** @type {HTMLAnchorElement} */
    const anchor = $('a', figure);
    /** @type {HTMLImageElement} */
    const thumbnail = $('img', figure);
    image.src = thumbnail.src;
    image.alt = thumbnail.alt;
    caption.innerHTML = $('figcaption', figure).innerHTML;
    link.href = anchor.href;
    const full = new Image();
    full.onload = () => { if (figures[index] === figure) image.src = full.src; };
    full.src = anchor.dataset.preview || anchor.href;
  };
  figures.forEach((figure, i) => {
    $('a', figure).addEventListener('click', (event) => {
      if (event.metaKey || event.ctrlKey || event.shiftKey) return;
      event.preventDefault();
      show(i);
      dialog.showModal();
    });
  });
  $('.lightbox-prev', dialog).addEventListener('click', () => show(index - 1));
  $('.lightbox-next', dialog).addEventListener('click', () => show(index + 1));
  $('.lightbox-close', dialog).addEventListener('click', () => dialog.close());
  dialog.addEventListener('click', (event) => { if (event.target === dialog) dialog.close(); });
  dialog.addEventListener('keydown', (event) => {
    if (event.key === 'ArrowLeft') show(index - 1);
    if (event.key === 'ArrowRight') show(index + 1);
  });
}

function installTopbar() {
  const bar = $('.topbar');
  const update = () => bar.classList.toggle('solid', window.scrollY > window.innerHeight * 0.6);
  window.addEventListener('scroll', update, { passive: true });
  update();
}

async function main() {
  installTopbar();
  installLightbox();
  const [config, manifest] = await Promise.all([
    fetch(new URL('scenes.json', liveBase)).then((r) => r.json()),
    fetch(new URL('data/manifest.json', liveBase)).then((r) => r.json()),
  ]);
  state.config = config;
  state.manifest = manifest;
  buildRail();
  installInteraction();
  const requested = location.hash.startsWith('#live/') ? location.hash.slice(6) : null;
  const initial = config.scenes.find((s) => s.id === requested) || config.scenes[0];
  await selectScene(initial.id, { initial: true });
  if (requested) (matchMedia('(max-width: 960px)').matches ? $('.stage-shell') : ui.hero).scrollIntoView();
  state.support = await detectSupport();
  const missing = typeof DecompressionStream !== 'function' || typeof WebAssembly !== 'object';
  if (missing || !state.support.jspi) {
    setStatus('error', 'This browser cannot run VTK.wasm');
    setLoader(true, {
      label: 'Live rendering is not available in this browser',
      detail: missing
        ? 'The published renders are below.'
        : 'VTK.wasm needs WebAssembly JavaScript Promise Integration, available in Chrome and Edge 137 or later. The published renders are below.',
      fraction: 1,
    });
    return;
  }
  const saveData = navigator.connection?.saveData;
  if (saveData) {
    setStatus('idle', 'Live viewer paused to save data');
    setLoader(true, {
      label: 'Render this scene live',
      detail: `Downloads ${formatMB(config.runtime.bundleBytes)} of VTK.wasm, then the scene data`,
      fraction: 0,
      action: { label: 'Start', onClick: () => start() },
    });
    return;
  }
  start();
}

main().catch((error) => {
  console.error(error);
  setStatus('error', 'Live viewer unavailable');
});
