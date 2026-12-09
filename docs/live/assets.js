import { fetchWithProgress } from './runtime.js';

export class Downloads {
  constructor(onProgress) {
    this.onProgress = onProgress;
    this.items = new Map();
    this.cache = new Map();
  }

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

async function gunzip(bytes) {
  const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'));
  return new Uint8Array(await new Response(stream).arrayBuffer());
}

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
