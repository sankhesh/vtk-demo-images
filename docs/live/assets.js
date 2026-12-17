import { fetchWithProgress } from './runtime.js';

/** @typedef {import('@kitware/vtk-wasm').VtkNamespace} VtkNamespace */
/** @typedef {import('@kitware/vtk-wasm').StandaloneSession} StandaloneSession */
/** @typedef {(received: number, total: number) => void} ProgressCallback */

export class Downloads {
  /** @param {ProgressCallback} [onProgress] */
  constructor(onProgress) {
    this.onProgress = onProgress;
    this.items = new Map();
    this.cache = new Map();
  }

  /**
   * @param {string} url
   * @param {number} [bytes] expected size, for progress before the response arrives
   * @returns {Promise<Uint8Array<ArrayBuffer>>}
   */
  get(url, bytes) {
    if (this.cache.has(url)) return this.cache.get(url);
    const item = { received: 0, total: bytes || 0 };
    this.items.set(url, item);
    const promise = fetchWithProgress(url, bytes, (received, total) => {
      item.received = received;
      item.total = total;
      this.report();
    }).catch((error) => {
      this.cache.delete(url);
      throw error;
    });
    this.cache.set(url, promise);
    return promise;
  }

  report() {
    let received = 0;
    let total = 0;
    for (const item of this.items.values()) {
      received += item.received;
      total += Math.max(item.total, item.received);
    }
    this.onProgress?.(received, total);
  }

  reset() {
    this.items.clear();
  }
}

/** @param {Uint8Array<ArrayBuffer>} bytes */
export async function gunzip(bytes) {
  const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'));
  return new Uint8Array(await new Response(stream).arrayBuffer());
}

/**
 * @param {VtkNamespace} vtk
 * @param {StandaloneSession} session
 * @param {Uint8Array} bytes
 */
export function polyDataFromVTP(vtk, session, bytes) {
  const chars = vtk.vtkCharArray();
  chars.setNumberOfValues(bytes.length);
  session.typedArrayInterface.toJSTypedArray(chars).set(new Int8Array(bytes.buffer, bytes.byteOffset, bytes.length));
  chars.modified();
  const reader = vtk.vtkXMLPolyDataReader();
  reader.readFromInputStringOn();
  reader.setInputArray(chars);
  return { reader, chars };
}

export async function decodeRGBE(bytes, width, height, gain = 1) {
  const raw = await gunzip(bytes);
  if (raw.length !== width * height * 4) throw new Error('Unexpected environment size');
  const out = new Float32Array(width * height * 4);
  const scale = new Float32Array(256);
  for (let e = 1; e < 256; e += 1) scale[e] = Math.pow(2, e - 136) * gain;
  for (let i = 0; i < width * height; i += 1) {
    const k = 4 * i;
    const f = scale[raw[k + 3]];
    out[k] = (raw[k] + 0.5) * f * (raw[k + 3] ? 1 : 0);
    out[k + 1] = (raw[k + 1] + 0.5) * f * (raw[k + 3] ? 1 : 0);
    out[k + 2] = (raw[k + 2] + 0.5) * f * (raw[k + 3] ? 1 : 0);
    out[k + 3] = 1;
  }
  return out;
}

// Halves an RGBA float image by averaging 2x2 blocks; width and height must be even.
export function halveRGBA(pixels, width, height) {
  const w = width >> 1;
  const h = height >> 1;
  const out = new Float32Array(w * h * 4);
  for (let y = 0; y < h; y += 1) {
    for (let x = 0; x < w; x += 1) {
      const a = 4 * (2 * y * width + 2 * x);
      const b = a + 4 * width;
      const o = 4 * (y * w + x);
      for (let c = 0; c < 4; c += 1) out[o + c] = 0.25 * (pixels[a + c] + pixels[a + 4 + c] + pixels[b + c] + pixels[b + 4 + c]);
    }
  }
  return { pixels: out, width: w, height: h };
}

const SRGB_ENCODE = (() => {
  const table = new Uint8Array(4096);
  for (let i = 0; i < table.length; i += 1) {
    const v = i / (table.length - 1);
    table[i] = Math.round(255 * (v <= 0.0031308 ? 12.92 * v : 1.055 * Math.pow(v, 1 / 2.4) - 0.055));
  }
  return table;
})();

// Averages three interleaved channels over a (2 * radius + 1) pixel window along each axis of an
// equirectangular image while keeping their sum: longitude wraps around, and at the poles each
// row shares its value only among the rows that exist.
function spread(values, width, height, radius) {
  const stride = width * 3;
  const row = new Float32Array(stride);
  const span = 2 * radius + 1;
  for (let y = 0; y < height; y += 1) {
    const base = y * stride;
    row.set(values.subarray(base, base + stride));
    for (let c = 0; c < 3; c += 1) {
      let sum = 0;
      for (let dx = -radius; dx <= radius; dx += 1) sum += row[((dx + width) % width) * 3 + c];
      for (let x = 0; x < width; x += 1) {
        values[base + x * 3 + c] = sum / span;
        sum += row[((x + radius + 1) % width) * 3 + c] - row[((x - radius + width) % width) * 3 + c];
      }
    }
  }
  const shares = new Float32Array(values.length);
  for (let y = 0; y < height; y += 1) {
    const rows = Math.min(y + radius, height - 1) - Math.max(y - radius, 0) + 1;
    for (let k = y * stride, end = k + stride; k < end; k += 1) shares[k] = values[k] / rows;
  }
  const sum = new Float32Array(stride);
  for (let s = 0; s <= Math.min(radius, height - 1); s += 1) {
    for (let k = 0; k < stride; k += 1) sum[k] += shares[s * stride + k];
  }
  for (let y = 0; y < height; y += 1) {
    values.set(sum, y * stride);
    const add = y + radius + 1;
    const remove = y - radius;
    if (add < height) for (let k = 0; k < stride; k += 1) sum[k] += shares[add * stride + k];
    if (remove >= 0) for (let k = 0; k < stride; k += 1) sum[k] -= shares[remove * stride + k];
  }
}

// Encodes linear HDR RGBA pixels of an equirectangular map as 8-bit sRGB RGBA, for devices that
// cannot filter 32-bit float textures. Clipping at 1.0 alone discards about half of the light in
// these environments, because it sits in a few very bright pixels (softboxes, the sun). With
// conserveEnergy, each pass moves the light above 1.0 into a wider neighborhood, weighted by
// solid angle, which keeps the total light and its direction for image-based lighting at the
// cost of softer reflections. A backdrop only needs the clip, since the display clips it anyway.
export function environmentToSRGB8(pixels, width, height, { conserveEnergy = false } = {}) {
  const count = width * height;
  const stride = width * 3;
  const rgb = new Float32Array(count * 3);
  for (let i = 0; i < count; i += 1) {
    rgb[3 * i] = pixels[4 * i];
    rgb[3 * i + 1] = pixels[4 * i + 1];
    rgb[3 * i + 2] = pixels[4 * i + 2];
  }
  if (conserveEnergy) {
    const weight = Float32Array.from({ length: height }, (_, y) => Math.sin(((y + 0.5) / height) * Math.PI));
    const excess = new Float32Array(count * 3);
    for (let pass = 0, radius = 2; pass < 12; pass += 1, radius = Math.min(2 * radius, width >> 2)) {
      let over = false;
      for (let y = 0; y < height; y += 1) {
        for (let k = y * stride, end = k + stride; k < end; k += 1) {
          const v = rgb[k];
          if (v > 1) {
            excess[k] = (v - 1) * weight[y];
            rgb[k] = 1;
            over = true;
          } else {
            excess[k] = 0;
          }
        }
      }
      if (!over) break;
      spread(excess, width, height, radius);
      for (let y = 0; y < height; y += 1) {
        const inverse = 1 / weight[y];
        for (let k = y * stride, end = k + stride; k < end; k += 1) rgb[k] += excess[k] * inverse;
      }
    }
  }
  const last = SRGB_ENCODE.length - 1;
  const out = new Uint8Array(count * 4);
  for (let i = 0; i < count; i += 1) {
    for (let c = 0; c < 3; c += 1) {
      const v = rgb[3 * i + c];
      out[4 * i + c] = SRGB_ENCODE[v >= 1 ? last : v > 0 ? Math.round(v * last) : 0];
    }
    out[4 * i + 3] = 255;
  }
  return out;
}

/**
 * @param {VtkNamespace} vtk
 * @param {StandaloneSession} session
 * @param {Uint8Array | Float32Array} pixels
 * @param {number} width
 * @param {number} height
 * @param {number} components
 */
export function textureFromPixels(vtk, session, pixels, width, height, components, { srgb = false, mipmap = true } = {}) {
  const image = vtk.vtkImageData();
  image.setDimensions(width, height, 1);
  image.getPointData().setScalars(session.typedArrayInterface.toVTKAoSArray(pixels, components, 'pixels'));
  const texture = vtk.vtkTexture();
  texture.setColorModeToDirectScalars();
  texture.setInputData(image);
  texture.interpolateOn();
  if (mipmap) texture.mipmapOn();
  texture.setUseSRGBColorSpace(srgb);
  return { texture, image };
}

/** @param {Uint8Array<ArrayBuffer>} bytes */
export async function decodeImage(bytes) {
  const blob = new Blob([bytes], { type: 'image/jpeg' });
  const bitmap = await createImageBitmap(blob, { colorSpaceConversion: 'none', premultiplyAlpha: 'none' });
  const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
  const context = canvas.getContext('2d', { willReadFrequently: true });
  context.drawImage(bitmap, 0, 0);
  const data = context.getImageData(0, 0, bitmap.width, bitmap.height).data;
  bitmap.close();
  return { pixels: new Uint8Array(data.buffer, data.byteOffset, data.length), width: canvas.width, height: canvas.height };
}
