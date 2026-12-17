const CACHE_NAME = 'vtk-demo-images-runtime';

export async function detectSupport() {
  const support = {
    webgpu: false,
    jspi: typeof WebAssembly?.Suspending === 'function' && typeof WebAssembly?.promising === 'function',
    adapter: null,
    float32Filterable: false,
  };
  if (navigator.gpu) {
    try {
      const adapter = await navigator.gpu.requestAdapter({ powerPreference: 'high-performance' });
      if (adapter) {
        support.webgpu = true;
        support.float32Filterable = adapter.features.has('float32-filterable');
        /** @type {Partial<GPUAdapterInfo>} */
        const info = adapter.info || {};
        support.adapter = [info.vendor, info.architecture, info.description].filter(Boolean).join(' ').trim() || null;
      }
    } catch {
      support.webgpu = false;
    }
  }
  // The VTK.wasm bundle is built with JSPI and needs it on both backends, so app.js stops early
  // without it; WebGPU also needs an adapter.
  support.backend = support.webgpu && support.jspi ? 'webgpu' : 'webgl';
  // Whether the device can sample 32-bit float textures with linear filtering, which the HDR
  // environments need: optional on both backends and often missing on phones.
  support.filterableFloat = support.backend === 'webgpu' ? support.float32Filterable : webglFloatLinear();
  return support;
}

function webglFloatLinear() {
  try {
    const gl = document.createElement('canvas').getContext('webgl2');
    if (!gl) return false;
    const supported = !!gl.getExtension('OES_texture_float_linear');
    gl.getExtension('WEBGL_lose_context')?.loseContext();
    return supported;
  } catch {
    return false;
  }
}

async function cachedResponse(url) {
  if (!('caches' in window)) return null;
  try {
    const cache = await caches.open(CACHE_NAME);
    return (await cache.match(url)) || null;
  } catch {
    return null;
  }
}

async function storeResponse(url, bytes) {
  if (!('caches' in window)) return;
  try {
    const cache = await caches.open(CACHE_NAME);
    for (const request of await cache.keys()) {
      if (request.url !== url) await cache.delete(request);
    }
    await cache.put(url, new Response(bytes, { headers: { 'Content-Type': 'application/gzip' } }));
  } catch {
    // Cache Storage is a convenience; quota or privacy settings may refuse it.
  }
}

export async function fetchWithProgress(url, expectedBytes, onProgress) {
  const response = await fetch(url);
  if (!response.ok) throw new Error(`${url}: HTTP ${response.status}`);
  const total = Number(response.headers.get('Content-Length')) || expectedBytes || 0;
  if (!response.body) {
    const buffer = new Uint8Array(await response.arrayBuffer());
    onProgress?.(buffer.length, buffer.length);
    return buffer;
  }
  const reader = response.body.getReader();
  const chunks = [];
  let received = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    chunks.push(value);
    received += value.length;
    onProgress?.(received, Math.max(total, received));
  }
  const bytes = new Uint8Array(received);
  let offset = 0;
  for (const chunk of chunks) {
    bytes.set(chunk, offset);
    offset += chunk.length;
  }
  return bytes;
}

/** @typedef {Awaited<ReturnType<typeof loadRuntime>>} Runtime */
/** @typedef {(stage: 'download' | 'compile', received?: number, total?: number, cached?: boolean) => void} StageCallback */

/**
 * Downloads (or takes from Cache Storage) the VTK.wasm bundle and starts a session on it.
 * @param {object} options
 * @param {string} options.loader URL of the `@kitware/vtk-wasm` ES module, relative to the page
 * @param {string} options.bundle URL of the VTK.wasm bundle, relative to the page
 * @param {number} options.bundleBytes
 * @param {'webgpu' | 'webgl'} options.backend
 * @param {StageCallback} [options.onStage]
 */
export async function loadRuntime({ loader, bundle, bundleBytes, backend, onStage }) {
  const absolute = new URL(bundle, document.baseURI).href;
  let bytes = null;
  const cached = await cachedResponse(absolute);
  if (cached) {
    onStage?.('download', 1, 1, true);
    bytes = new Uint8Array(await cached.arrayBuffer());
  } else {
    bytes = await fetchWithProgress(absolute, bundleBytes, (received, total) => onStage?.('download', received, total));
    storeResponse(absolute, bytes);
  }
  onStage?.('compile');
  /** @type {typeof import('@kitware/vtk-wasm')} */
  const { loadAsync } = await import(new URL(loader, document.baseURI).href);
  const blobUrl = URL.createObjectURL(new Blob([bytes], { type: 'application/gzip' }));
  const quiet = (text) => {
    if (/not permitted|GetClassName/.test(text)) return;
    console.warn(text);
  };
  try {
    const runtime = await loadAsync({
      url: blobUrl,
      rendering: backend,
      exec: backend === 'webgpu' ? 'async' : 'sync',
      printErr: quiet,
    });
    const session = runtime.createStandaloneSession();
    const wasmModule = /** @type {{ getVTKVersion?: () => string }} */ (session.wasmModule);
    const version = wasmModule.getVTKVersion?.() || null;
    return { runtime, session, vtk: session.vtk, version, backend };
  } finally {
    URL.revokeObjectURL(blobUrl);
  }
}
