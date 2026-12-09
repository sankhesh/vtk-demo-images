var ue = (t) => {
  throw TypeError(t);
};
var se = (t, e, r) => e.has(t) || ue("Cannot " + r);
var c = (t, e, r) => (se(t, e, "read from private field"), r ? r.call(t) : e.get(t)), m = (t, e, r) => e.has(t) ? ue("Cannot add the same private member more than once") : e instanceof WeakSet ? e.add(t) : e.set(t, r), T = (t, e, r, n) => (se(t, e, "write to private field"), n ? n.call(t, r) : e.set(t, r), r), $ = (t, e, r) => (se(t, e, "access private method"), r);
var pt = typeof globalThis < "u" ? globalThis : typeof window < "u" ? window : typeof global < "u" ? global : typeof self < "u" ? self : {};
function Ie(t) {
  return t && t.__esModule && Object.prototype.hasOwnProperty.call(t, "default") ? t.default : t;
}
var J = { exports: {} }, Pe = J.exports, he;
function We() {
  return he || (he = 1, (function(t, e) {
    (function(r, n) {
      t.exports = n();
    })(Pe, function() {
      function r(o) {
        function d(g) {
          for (var S = 0, k = h.length; S < k; ++S) h[S](g);
          f.push(g);
        }
        if (typeof Promise != "function") throw new Error("Promise implementation not available in this environment.");
        var h = [], f = [], w = new Promise(function(g, S) {
          o(g, S, d);
        });
        w.progress = function(g) {
          if (typeof g != "function") throw new Error("cb is not a function.");
          for (var S = 0, k = f.length; S < k; ++S) g(f[S]);
          return h.push(g), w;
        };
        var v = w.then;
        return w.then = function(g, S, k) {
          return v.call(w, g, S), k !== void 0 && w.progress(k), w;
        }, w;
      }
      function n(o) {
        if (!(o instanceof ArrayBuffer)) throw new TypeError("arrayBuffer is not an instance of ArrayBuffer.");
        if (!a.Worker) throw new Error("Worker implementation is not available in this environment.");
        return new r(function(d, h, f) {
          var w = new Worker(i), v = [];
          w.onerror = function(g) {
            h(g);
          }, w.onmessage = function(g) {
            switch (g = g.data, g.type) {
              case "log":
                console[g.data.level]("Worker: " + g.data.msg);
                break;
              case "extract":
                var S = s(g.data);
                v.push(S), f(S);
                break;
              case "complete":
                w.terminate(), d(v);
                break;
              case "error":
                w.terminate(), h(new Error(g.data.message));
                break;
              default:
                w.terminate(), h(new Error("Unknown message from worker: " + g.type));
            }
          }, w.postMessage({ type: "extract", buffer: o }, [o]);
        });
      }
      function s(o) {
        return Object.defineProperties(o, l), o;
      }
      var i, a = window || this, u = a.URL || a.webkitURL, l = { blob: { get: function() {
        return this._blob || (this._blob = new Blob([this.buffer]));
      } }, getBlobUrl: { value: function() {
        return this._blobUrl || (this._blobUrl = u.createObjectURL(this.blob));
      } }, readAsString: { value: function() {
        for (var o = this.buffer, d = o.byteLength, h = 1, f = new DataView(o), w = [], v = 0; v < d; ++v) {
          var g = f.getUint8(v * h, !0);
          w.push(g);
        }
        return this._string = String.fromCharCode.apply(null, w);
      } }, readAsJSON: { value: function() {
        return JSON.parse(this.readAsString());
      } } };
      return i = (window || this).URL.createObjectURL(new Blob(['"use strict";function UntarWorker(){}function decodeUTF8(e){for(var r="",t=0;t<e.length;){var a=e[t++];if(a>127){if(a>191&&a<224){if(t>=e.length)throw"UTF-8 decode: incomplete 2-byte sequence";a=(31&a)<<6|63&e[t]}else if(a>223&&a<240){if(t+1>=e.length)throw"UTF-8 decode: incomplete 3-byte sequence";a=(15&a)<<12|(63&e[t])<<6|63&e[++t]}else{if(!(a>239&&a<248))throw"UTF-8 decode: unknown multibyte start 0x"+a.toString(16)+" at index "+(t-1);if(t+2>=e.length)throw"UTF-8 decode: incomplete 4-byte sequence";a=(7&a)<<18|(63&e[t])<<12|(63&e[++t])<<6|63&e[++t]}++t}if(a<=65535)r+=String.fromCharCode(a);else{if(!(a<=1114111))throw"UTF-8 decode: code point 0x"+a.toString(16)+" exceeds UTF-16 reach";a-=65536,r+=String.fromCharCode(a>>10|55296),r+=String.fromCharCode(1023&a|56320)}}return r}function PaxHeader(e){this._fields=e}function TarFile(){}function UntarStream(e){this._bufferView=new DataView(e),this._position=0}function UntarFileStream(e){this._stream=new UntarStream(e),this._globalPaxHeader=null}if(UntarWorker.prototype={onmessage:function(e){try{if("extract"!==e.data.type)throw new Error("Unknown message type: "+e.data.type);this.untarBuffer(e.data.buffer)}catch(r){this.postError(r)}},postError:function(e){this.postMessage({type:"error",data:{message:e.message}})},postLog:function(e,r){this.postMessage({type:"log",data:{level:e,msg:r}})},untarBuffer:function(e){try{for(var r=new UntarFileStream(e);r.hasNext();){var t=r.next();this.postMessage({type:"extract",data:t},[t.buffer])}this.postMessage({type:"complete"})}catch(a){this.postError(a)}},postMessage:function(e,r){self.postMessage(e,r)}},"undefined"!=typeof self){var worker=new UntarWorker;self.onmessage=function(e){worker.onmessage(e)}}PaxHeader.parse=function(e){for(var r=new Uint8Array(e),t=[];r.length>0;){var a=parseInt(decodeUTF8(r.subarray(0,r.indexOf(32)))),n=decodeUTF8(r.subarray(0,a)),i=n.match(/^\\d+ ([^=]+)=(.*)\\n$/);if(null===i)throw new Error("Invalid PAX header data format.");var s=i[1],o=i[2];0===o.length?o=null:null!==o.match(/^\\d+$/)&&(o=parseInt(o));var f={name:s,value:o};t.push(f),r=r.subarray(a)}return new PaxHeader(t)},PaxHeader.prototype={applyHeader:function(e){this._fields.forEach(function(r){var t=r.name,a=r.value;"path"===t?(t="name",void 0!==e.prefix&&delete e.prefix):"linkpath"===t&&(t="linkname"),null===a?delete e[t]:e[t]=a})}},UntarStream.prototype={readString:function(e){for(var r=1,t=e*r,a=[],n=0;n<e;++n){var i=this._bufferView.getUint8(this.position()+n*r,!0);if(0===i)break;a.push(i)}return this.seek(t),String.fromCharCode.apply(null,a)},readBuffer:function(e){var r;if("function"==typeof ArrayBuffer.prototype.slice)r=this._bufferView.buffer.slice(this.position(),this.position()+e);else{r=new ArrayBuffer(e);var t=new Uint8Array(r),a=new Uint8Array(this._bufferView.buffer,this.position(),e);t.set(a)}return this.seek(e),r},seek:function(e){this._position+=e},peekUint32:function(){return this._bufferView.getUint32(this.position(),!0)},position:function(e){return void 0===e?this._position:void(this._position=e)},size:function(){return this._bufferView.byteLength}},UntarFileStream.prototype={hasNext:function(){return this._stream.position()+4<this._stream.size()&&0!==this._stream.peekUint32()},next:function(){return this._readNextFile()},_readNextFile:function(){var e=this._stream,r=new TarFile,t=!1,a=null,n=e.position(),i=n+512;switch(r.name=e.readString(100),r.mode=e.readString(8),r.uid=parseInt(e.readString(8)),r.gid=parseInt(e.readString(8)),r.size=parseInt(e.readString(12),8),r.mtime=parseInt(e.readString(12),8),r.checksum=parseInt(e.readString(8)),r.type=e.readString(1),r.linkname=e.readString(100),r.ustarFormat=e.readString(6),r.ustarFormat.indexOf("ustar")>-1&&(r.version=e.readString(2),r.uname=e.readString(32),r.gname=e.readString(32),r.devmajor=parseInt(e.readString(8)),r.devminor=parseInt(e.readString(8)),r.namePrefix=e.readString(155),r.namePrefix.length>0&&(r.name=r.namePrefix+"/"+r.name)),e.position(i),r.type){case"0":case"":r.buffer=e.readBuffer(r.size);break;case"1":break;case"2":break;case"3":break;case"4":break;case"5":break;case"6":break;case"7":break;case"g":t=!0,this._globalPaxHeader=PaxHeader.parse(e.readBuffer(r.size));break;case"x":t=!0,a=PaxHeader.parse(e.readBuffer(r.size))}void 0===r.buffer&&(r.buffer=new ArrayBuffer(0));var s=i+r.size;return r.size%512!==0&&(s+=512-r.size%512),e.position(s),t&&(r=this._readNextFile()),null!==this._globalPaxHeader&&this._globalPaxHeader.applyHeader(r),null!==a&&a.applyHeader(r),r}};'])), n;
    });
  })(J)), J.exports;
}
var Le = We();
const Fe = /* @__PURE__ */ Ie(Le);
function V(t) {
  return typeof t != "string" ? (console.warn("stripLeadingDotSlash: provided path is not a string"), "") : t.replace(/^\.\//, "");
}
function Be(t) {
  if (typeof t != "string")
    return !1;
  const e = t.trimStart();
  return /^<\s*!DOCTYPE\s+html\b/i.test(e) || /^<\s*html[\s>]/i.test(e);
}
const ee = Object.freeze({
  WEBGL: "webgl",
  WEBGPU: "webgpu"
}), D = Object.freeze({
  SYNC: "sync",
  ASYNC: "async"
}), je = "vtk", Ne = !0, Oe = Object.freeze({
  rendering: ee.WEBGL,
  exec: D.SYNC
}), ze = ".wasm", we = ".mjs", me = Object.freeze({
  WASM: "application/wasm",
  JAVASCRIPT: "application/javascript"
});
function ae(t, e) {
  const r = `${t}WebAssembly`;
  return (e == null ? void 0 : e.exec) === D.ASYNC ? [`${r}Async`, r] : [r];
}
async function He(t) {
  const e = await fetch(t);
  if (!e.ok)
    throw new Error(`Could not fetch gzip bundle from ${t} - response status: ${e.status}`);
  const r = await e.arrayBuffer(), n = new Uint8Array(r);
  if (n.length >= 2 && n[0] === 31 && n[1] === 139) {
    const s = new Response(r).body.pipeThrough(new DecompressionStream("gzip"));
    return await new Response(s).arrayBuffer();
  }
  return r;
}
async function Ve(t, e, r) {
  const n = await Fe(t);
  for (const s of ae(r, e)) {
    const i = `${s}${we}`, a = `${s}${ze}`, u = n.find((o) => V(o.name) === i), l = n.find((o) => V(o.name) === a);
    if (u !== void 0 && l !== void 0) {
      const o = new TextDecoder(), d = /* @__PURE__ */ new Map();
      for (const h of n) {
        const f = V(h.name).match(/(?:^|\/)types\/(vtk[^/]+)\.json$/);
        f && d.set(f[1], o.decode(h.buffer));
      }
      return { js: u, wasm: l, manifests: d.size > 0 ? d : null };
    }
  }
}
function te(t) {
  return `${t.charAt(0).toLowerCase()}${t.slice(1)}`;
}
function be(t) {
  return `${t.charAt(0).toUpperCase()}${t.slice(1)}`;
}
function Te(t) {
  const e = {};
  return Object.entries(t).forEach(([r, n]) => {
    e[be(r)] = n;
  }), e;
}
function le(t) {
  const e = {};
  return Object.entries(t).forEach(([r, n]) => {
    e[te(r)] = n;
  }), e;
}
function De(t) {
  const e = /* @__PURE__ */ new Map();
  for (const [r, n] of Object.entries(t.methods ?? {})) {
    const s = typeof n == "object" && n !== null ? !!n.maySuspend : !!n;
    e.set(te(r), { cxxName: r, maySuspend: s });
  }
  return { inherits: t.inherits || null, methods: e };
}
function Se(t, e) {
  const r = /* @__PURE__ */ new Map();
  function n(a) {
    if (!r.has(a)) {
      const u = t(a);
      r.set(a, u ? De(u) : null);
    }
    return r.get(a);
  }
  const s = /* @__PURE__ */ new Map();
  function i(a, u = /* @__PURE__ */ new Set()) {
    if (s.has(a))
      return s.get(a);
    if (u.has(a))
      return console.warn(`Inheritance cycle at ${a}; treating as root.`), /* @__PURE__ */ new Map();
    u.add(a);
    const l = n(a), o = new Map(
      l != null && l.inherits ? i(l.inherits, u) : void 0
    );
    if (l)
      for (const [d, h] of l.methods)
        o.set(d, h);
    return u.delete(a), s.set(a, o), o;
  }
  return {
    /** Whether the table knows anything about `className`. */
    hasClass(a) {
      return e(a);
    },
    /**
     * @returns {{cxxName: string, maySuspend: boolean} | undefined} the method
     *          named `jsName` on `className` or any of its ancestors.
     */
    lookup(a, u) {
      return i(a).get(u);
    }
  };
}
function Ge(t) {
  return Se(
    (e) => {
      const r = t.get(e);
      if (r === void 0)
        return null;
      try {
        return JSON.parse(r);
      } catch (n) {
        return console.warn(`Could not parse manifest for ${e}:`, n), null;
      }
    },
    (e) => t.has(e)
  );
}
function Ke(t) {
  return Se(
    (e) => t[e] ?? null,
    (e) => Object.hasOwn(t, e)
  );
}
const de = /* @__PURE__ */ new Map([
  ["Int8Array", "vtkTypeInt8Array"],
  ["Uint8Array", "vtkTypeUInt8Array"],
  ["Uint8ClampedArray", "vtkTypeUInt8Array"],
  ["Int16Array", "vtkTypeInt16Array"],
  ["Uint16Array", "vtkTypeUInt16Array"],
  ["Int32Array", "vtkTypeInt32Array"],
  ["Uint32Array", "vtkTypeUInt32Array"],
  ["BigInt64Array", "vtkTypeInt64Array"],
  ["BigUint64Array", "vtkTypeUInt64Array"],
  ["Float32Array", "vtkTypeFloat32Array"],
  ["Float64Array", "vtkTypeFloat64Array"]
]), Ye = /* @__PURE__ */ new Map([
  [2, "signed"],
  // VTK_CHAR
  [15, "signed"],
  // VTK_SIGNED_CHAR
  [3, "unsigned"],
  // VTK_UNSIGNED_CHAR
  [4, "signed"],
  // VTK_SHORT
  [5, "unsigned"],
  // VTK_UNSIGNED_SHORT
  [6, "signed"],
  // VTK_INT
  [7, "unsigned"],
  // VTK_UNSIGNED_INT
  [8, "signed"],
  // VTK_LONG
  [9, "unsigned"],
  // VTK_UNSIGNED_LONG
  [10, "float"],
  // VTK_FLOAT
  [11, "float"],
  // VTK_DOUBLE
  [12, "signed"],
  // VTK_ID_TYPE
  [16, "signed"],
  // VTK_LONG_LONG
  [17, "unsigned"]
  // VTK_UNSIGNED_LONG_LONG
]), qe = {
  signed: { 1: Int8Array, 2: Int16Array, 4: Int32Array, 8: BigInt64Array },
  unsigned: {
    1: Uint8Array,
    2: Uint16Array,
    4: Uint32Array,
    8: BigUint64Array
  },
  float: { 4: Float32Array, 8: Float64Array }
};
function ve(t) {
  return ArrayBuffer.isView(t) && !(t instanceof DataView);
}
function oe(t) {
  let e = null;
  function r() {
    if (e === null) {
      const d = t._malloc(1);
      e = typeof d == "bigint", t._free(d);
    }
    return e;
  }
  function n(d) {
    return typeof d == "bigint" ? Number(d) : d;
  }
  function s(d) {
    return r() ? BigInt(d) : d;
  }
  function i(d) {
    const h = t._malloc(d);
    if (!h)
      throw new Error(
        `Could not allocate ${d} bytes on the WebAssembly heap.`
      );
    return h;
  }
  function a(d) {
    t._free(d);
  }
  function u(d, h, f) {
    return new f(
      t.HEAPU8.buffer,
      n(d),
      h
    );
  }
  function l(d) {
    if (!ve(d))
      throw new TypeError(
        `Expected a TypedArray, received ${typeof d}.`
      );
    const h = i(d.byteLength);
    return u(h, d.length, d.constructor).set(d), h;
  }
  function o(d, h, f) {
    return u(d, h, f).slice();
  }
  return {
    usesBigIntPointers: r,
    toSizeType: s,
    alloc: i,
    free: a,
    viewAt: u,
    copyToHeap: l,
    copyFromHeap: o
  };
}
function Ae(t, e) {
  function r(s, i = 1, a = "") {
    if (!ve(s))
      throw new TypeError(
        `Expected a TypedArray, received ${typeof s}.`
      );
    const u = de.get(s.constructor.name);
    if (!u)
      throw new TypeError(
        `${s.constructor.name} has no VTK array-of-structs equivalent. Supported: ${[...new Set(de.keys())].join(", ")}.`
      );
    if (!Number.isInteger(i) || i < 1)
      throw new RangeError(
        `numberOfComponents must be a positive integer, received ${i}.`
      );
    if (s.length % i !== 0)
      throw new RangeError(
        `A ${s.length}-element array does not divide into tuples of ${i}.`
      );
    const l = t.copyToHeap(s);
    try {
      const o = e[u]({ numberOfComponents: i, name: a });
      return o.setArray(l, t.toSizeType(s.length), 0), o;
    } catch (o) {
      throw t.free(l), o;
    }
  }
  function n(s) {
    const i = Number(s.getDataType()), a = Ye.get(i), u = Number(s.getDataTypeSize()), l = a ? qe[a][u] : void 0;
    if (!l)
      throw new TypeError(
        `${s.className} holds ${u}-byte values of VTK data type ${i}, which has no JavaScript TypedArray equivalent.`
      );
    return t.viewAt(
      s.getPointer(t.toSizeType(0)),
      Number(s.getNumberOfValues()),
      l
    );
  }
  return { ...t, toVTKAoSArray: r, toJSTypedArray: n };
}
function Ee(t, e) {
  return URL.createObjectURL(new Blob([t], { type: e }));
}
function Je(t) {
  URL.revokeObjectURL(t);
}
function Xe(t) {
  const e = Object.values(ee), r = Object.values(D);
  if (t.rendering !== void 0 && !e.includes(t.rendering))
    throw new Error(`Invalid rendering backend: ${t.rendering}. Valid options are: ${e.join(", ")}`);
  if (t.exec !== void 0 && !r.includes(t.exec))
    throw new Error(`Invalid execution mode: ${t.exec}. Valid options are: ${r.join(", ")}`);
}
function Ze(t) {
  return (t == null ? void 0 : t.rendering) === ee.WEBGPU && (t == null ? void 0 : t.exec) !== D.ASYNC ? (console.warn('WebGPU rendering requires async execution mode. Switching exec to "async".'), { ...t, exec: D.ASYNC }) : t;
}
function Qe(t, e) {
  const r = {};
  let n = null;
  e != null && (r.locateFile = (i) => {
    const a = V(i), u = V(e.name);
    return a === u ? (n = Ee(e.buffer, me.WASM), n) : new URL(i, import.meta.url).href;
  });
  let s = t == null ? void 0 : t.onRuntimeInitialized;
  if (r.onRuntimeInitialized = () => {
    typeof s == "function" && s(), n !== null && URL.revokeObjectURL(n);
  }, (t == null ? void 0 : t.rendering) === ee.WEBGPU) {
    const i = Array.isArray(t == null ? void 0 : t.preRun) ? t.preRun : t != null && t.preRun ? [t.preRun] : [];
    r.preRun = [
      (a) => {
        a.ENV.VTK_FACTORY_PREFER = "RenderingBackend=WebGPU";
      },
      ...i
    ];
  }
  {
    const i = t == null ? void 0 : t.print;
    if (i != null) {
      if (typeof i != "function")
        throw new Error("config.print must be a function, if provided");
      r.print = (a) => {
        i(a);
      };
    }
  }
  {
    const i = t == null ? void 0 : t.printErr;
    if (i != null) {
      if (typeof i != "function")
        throw new Error("config.printErr must be a function, if provided");
      r.printErr = (a) => {
        i(a);
      };
    }
  }
  return r;
}
async function et(t) {
  let e;
  try {
    e = await fetch(t);
  } catch {
    return null;
  }
  if (!e.ok)
    return null;
  const r = await e.text();
  return Be(r) ? null : t;
}
async function tt(t, e, r) {
  t = String(t).replace(/\/+$/, "");
  const n = typeof document < "u" ? document.baseURI : void 0;
  for (const s of ae(e, r)) {
    const i = `${s}${we}`, a = new URL(`${t}/${i}`, n).href, u = await et(a);
    if (u !== null)
      return u;
  }
  return null;
}
function rt(t, e, r, n) {
  const s = {};
  return Object.keys(n).forEach((i) => {
    s[te(i)] = () => e.decorateResult(t.get(r)[i]);
  }), s;
}
function nt(t, e, r, n) {
  const s = {};
  return Object.keys(n).forEach((i) => {
    s[te(i)] = (a) => t.set(r, e.decorateKwargs({ [i]: a }));
  }), s;
}
function ie(t, e, r, n, s, i) {
  if (r.has(s) && r.get(s).deref())
    return r.get(s).deref();
  const a = typeof t.invokeAsync == "function" ? t.invokeAsync.bind(t) : t.invoke.bind(t), u = [];
  function l() {
    if (typeof t.destroy != "function")
      return console.warn(
        "Cannot delete object: this session does not support destroying objects."
      ), !1;
    const b = t.destroy(s);
    if (b) {
      const p = r.delete(s);
      e.delete(p);
    }
    return b;
  }
  function o(b) {
    return t.set(s, n.decorateKwargs(Te(b)));
  }
  function d(b, p) {
    const U = t.observe(s, b, p);
    return u.push(U), U;
  }
  function h(b) {
    const p = u.indexOf(b);
    return p !== -1 && u.splice(p, 1), t.unObserve(s, b);
  }
  function f() {
    for (; u.length; )
      h(u.pop());
  }
  function w() {
    return t.printObjectToString(s);
  }
  function v() {
    return le(t.get(s));
  }
  const g = t.get(s), S = g == null ? void 0 : g.ClassName, k = rt(t, n, s, g), ce = nt(t, n, s, g), Ce = {
    $id: s,
    $obj: { Id: s },
    $set: o,
    $observe: d,
    toJSON: v,
    toString: w,
    $unObserve: h,
    $unObserveAll: f,
    $userData: {}
  }, re = new Proxy(Ce, {
    get(b, p, U) {
      if (b[p] !== void 0)
        return b[p];
      if (b.$userData[p] !== void 0)
        return b.$userData[p];
      if (p === "then")
        return U;
      if (p === "$state")
        return le(t.get(s));
      if (p === "$delete")
        return l;
      if (typeof p != "string")
        return;
      if (k[p])
        return k[p]();
      if (!i)
        return b[p] = async (...H) => {
          const ne = be(p), _e = n.decorateArgs(H), $e = await a(s, ne, _e);
          return n.decorateResult($e);
        }, b[p];
      const q = i.lookup(S, p);
      if (!q)
        throw new TypeError(
          i.hasClass(S) ? `'${p}' is not a property or method of ${S}.` : `Unknown class ${S}: cannot resolve '${p}'.`
        );
      return q.maySuspend && typeof t.invokeAsync == "function" ? b[p] = (...H) => t.invokeAsync(s, q.cxxName, n.decorateArgs(H)).then((ne) => n.decorateResult(ne)) : b[p] = (...H) => n.decorateResult(
        t.invoke(s, q.cxxName, n.decorateArgs(H))
      ), b[p];
    },
    set(b, p, U) {
      return ce[p] ? ce[p](U) : b.$userData[p] = U, !0;
    }
  });
  return r.set(s, new WeakRef(re)), e.set(re, !0), re;
}
function ke(t, e, r, n) {
  function s(h) {
    return e.has(h);
  }
  function i(h) {
    const f = {};
    return Object.entries(h).forEach(([w, v]) => {
      e.has(v) ? f[w] = v.$obj : f[w] = v;
    }), f;
  }
  function a(h) {
    return h.map((f) => e.has(f) ? f.$obj : f);
  }
  const u = { isVtkObject: s, decorateKwargs: i, decorateArgs: a };
  function l(h) {
    return h == null ? h : h != null && h.Id ? ie(
      t,
      e,
      r,
      u,
      h.Id,
      n
    ) : h;
  }
  u.decorateResult = l;
  function o(h) {
    return ie(
      t,
      e,
      r,
      u,
      h.Id || h,
      n
    );
  }
  function d(h, f) {
    if (typeof t.create != "function") {
      console.warn(
        `Cannot create '${h}': this session does not support creating objects.`
      );
      return;
    }
    const w = t.create(h);
    return f && t.set(w, i(Te(f))), ie(
      t,
      e,
      r,
      u,
      w,
      n
    );
  }
  return new Proxy(
    { getVtkObject: o },
    {
      get(h, f, w) {
        return f === "then" ? w : (h[f] || (h[f] = (v) => d(f, v)), h[f]);
      }
    }
  );
}
var M, R, I, Q, K, P;
class st {
  /**
   * @param {object} native - the C++ vtkStandaloneSession instance.
   * @param {object} module - the Emscripten module (for specialHTMLTargets access).
   * @param {object|null} [methodTable] - resolves method names and maySuspend
   *        flags for the proxy (see src/core/methodTable.js).
   */
  constructor(e, r, n = null) {
    m(this, M, null);
    m(this, R, null);
    m(this, I, !1);
    m(this, Q, /* @__PURE__ */ new WeakMap());
    m(this, K, /* @__PURE__ */ new Map());
    m(this, P, null);
    T(this, M, e), T(this, R, r), this.vtk = ke(e, c(this, Q), c(this, K), n);
  }
  get native() {
    return c(this, M);
  }
  get wasmModule() {
    return c(this, R);
  }
  get typedArrayInterface() {
    return c(this, P) || T(this, P, Ae(
      oe(c(this, R)),
      this.vtk
    )), c(this, P);
  }
  registerCanvas(e, r) {
    var n;
    return (n = c(this, R)) != null && n.specialHTMLTargets && (c(this, R).specialHTMLTargets[e] = r), e;
  }
  get disposed() {
    return c(this, I);
  }
  dispose() {
    var e;
    c(this, I) || (T(this, I, !0), c(this, K).clear(), typeof ((e = c(this, M)) == null ? void 0 : e.delete) == "function" && c(this, M).delete(), T(this, M, null));
  }
  [Symbol.dispose]() {
    this.dispose();
  }
}
M = new WeakMap(), R = new WeakMap(), I = new WeakMap(), Q = new WeakMap(), K = new WeakMap(), P = new WeakMap();
function Me(t) {
  t.type === "contextmenu" ? t.preventDefault() : (t.type === "click" || t.type === "mouseenter") && t.currentTarget.focus();
}
const Re = ["contextmenu", "click", "mouseenter"];
function it(t) {
  t && Re.forEach((e) => t.addEventListener(e, Me));
}
function fe(t) {
  t && Re.forEach((e) => t.removeEventListener(e, Me));
}
var y, E, x, Y, W, L, C, F, z, Ue, xe;
class at {
  /**
   * @param {object} native - the C++ vtkRemoteSession instance.
   * @param {object} wasmModule - the Emscripten module the session belongs to.
   * @param {object|null} [methodTable] - resolves method names and maySuspend
   *        flags for the proxy (see src/core/methodTable.js).
   */
  constructor(e, r, n = null) {
    m(this, z);
    m(this, y, null);
    m(this, E, null);
    m(this, x, !1);
    m(this, Y, null);
    m(this, W, null);
    m(this, L, null);
    m(this, C, /* @__PURE__ */ new Set());
    m(this, F, /* @__PURE__ */ new Map());
    var s, i, a, u;
    T(this, y, e), T(this, E, r), this._updateTail = Promise.resolve(), this._pendingUpdates = /* @__PURE__ */ new Map(), this.currentMTime = 1, this.stateMTimes = {}, this.hashesMTime = {}, this.pendingArrays = {}, this.networkFetchState = null, this.networkFetchHash = null, this.networkFetchStatus = null, this.networkFetchBatch = null, this.cameraIds = /* @__PURE__ */ new Set(), this.stateCache = {}, this.progressCallbacks = /* @__PURE__ */ new Set(), this.progressState = null, this.renderWindowSizes = {}, this.boundRenderWindows = /* @__PURE__ */ new Set(), this.renderWindowIdsWithRunningEventLoops = /* @__PURE__ */ new Set(), this.currentBlobs = {}, this.canvasTargets = /* @__PURE__ */ new Map(), T(this, Y, /* @__PURE__ */ new WeakMap()), T(this, W, /* @__PURE__ */ new Map()), this.vtk = ke(e, c(this, Y), c(this, W), n), [
      "vtkRenderWindow",
      "vtkEGLRenderWindow",
      "vtkOSOpenGLRenderWindow",
      "vtkXOpenGLRenderWindow",
      "vtkWin32OpenGLRenderWindow",
      "vtkCocoaRenderWindow",
      "vtkWebGPURenderWindow"
    ].forEach((l) => {
      e.skipProperty(l, "ShowWindow"), e.skipProperty(l, "Size"), e.skipProperty(l, "UseOffScreenBuffers");
    }), [
      "vtkRenderWindowInteractor",
      "vtkGenericRenderWindowInteractor",
      "vtkXRenderWindowInteractor",
      "vtkWin32RenderWindowInteractor",
      "vtkCocoaRenderWindowInteractor",
      "vtkAndroidRenderWindowInteractor",
      "vtkWebAssemblyRenderWindowInteractor"
    ].forEach((l) => e.skipProperty(l, "Size")), (i = (s = c(this, E)) == null ? void 0 : s._setDefaultExpandVTKCanvasToContainer) == null || i.call(s, !1), (u = (a = c(this, E)) == null ? void 0 : a._setDefaultInstallHTMLResizeObserver) == null || u.call(a, !1);
  }
  get native() {
    return c(this, y);
  }
  get wasmModule() {
    return c(this, E);
  }
  get typedArrayInterface() {
    return c(this, L) || T(this, L, Ae(
      oe(c(this, E)),
      this.vtk
    )), c(this, L);
  }
  startEventLoop(e) {
    const r = Number(e);
    this.canvasTargets.has(r) && !this.boundRenderWindows.has(r) && c(this, y).bindRenderWindow(r, this.getCanvasTarget(r)) && this.boundRenderWindows.add(r);
    const n = !!c(this, y).startEventLoop(e), s = c(this, F).get(r), i = !n && s !== void 0;
    return (n || i) && this.renderWindowIdsWithRunningEventLoops.add(r), i && $(this, z, Ue).call(this, r, s), n || i;
  }
  stopEventLoop(e) {
    return this.renderWindowIdsWithRunningEventLoops.delete(Number(e)), c(this, y).stopEventLoop(e);
  }
  bindNetwork(e, r, n, s = null) {
    this.networkFetchState = e, this.networkFetchHash = r, this.networkFetchStatus = n, this.networkFetchBatch = s;
  }
  addProgressCallback(e) {
    return e && this.progressCallbacks.add(e), () => {
      this.progressCallbacks.delete(e);
    };
  }
  emitProgress() {
    if (!this.progressCallbacks.size || !this.progressState)
      return;
    const { active: e, state: r, hash: n } = this.progressState, s = {
      active: e,
      state: {
        current: r.current,
        total: r.total
      },
      hash: {
        current: n.current,
        total: n.total
      }
    };
    this.progressCallbacks.forEach((i) => i(s));
  }
  incrementProgress(e) {
    if (!this.progressState)
      return;
    const r = this.progressState[e];
    r && (r.current = Math.min(r.current + 1, r.total), this.emitProgress());
  }
  freeMemory(e = 0) {
    const r = c(this, y).getTotalBlobMemoryUsage(), n = Number(e), s = /* @__PURE__ */ new Set();
    if (Object.values(this.currentBlobs).forEach((i) => {
      for (let a = 0; a < i.length; a++)
        s.add(i[a]);
    }), r > n) {
      const i = {};
      let a = this.currentMTime;
      for (Object.entries(this.hashesMTime).forEach(([u, l]) => {
        l < a && (a = l);
        const o = l.toString();
        i[o] ? i[o].push(u) : i[o] = [u];
      }); c(this, y).getTotalBlobMemoryUsage() > n && a < this.currentMTime; ) {
        const u = i[a];
        if (u)
          for (let l = 0; l < u.length; l++)
            s.has(u[l]) || (c(this, y).unRegisterBlob(u[l]), delete this.hashesMTime[u[l]]);
        a++;
      }
    }
  }
  async fetchStateAsync(e) {
    const r = await this.networkFetchState(e), n = r ? JSON.parse(r) : null;
    return n ? this.stateMTimes[n.Id] = n.MTime : delete this.stateMTimes[e], this.incrementProgress("state"), n;
  }
  async fetchHashAsync(e) {
    let r;
    return this.pendingArrays[e] ? (await this.pendingArrays[e], this.hashesMTime[e] = this.currentMTime, delete this.pendingArrays[e]) : (r = await this.networkFetchHash(e), c(this, y).registerBlob(e, r), this.hashesMTime[e] = this.currentMTime), this.incrementProgress("hash"), r;
  }
  async fetchBatchAsync(e, r) {
    const n = [], { states: s, hashes: i, next: a } = await this.networkFetchBatch(e, r);
    for (let l = 0; l < s.length; l++) {
      const o = s[l];
      o ? (this.stateMTimes[o.Id] = o.MTime, n.push(o)) : delete this.stateMTimes[e[l]], this.incrementProgress("state");
    }
    const u = Object.entries(i);
    for (let l = 0; l < u.length; l++) {
      const [o, d] = u[l];
      c(this, y).registerBlob(o, d), this.hashesMTime[o] = this.currentMTime, this.incrementProgress("hash");
    }
    return a && await this.fetchBatchAsync(a.states, a.hashes), n;
  }
  pushHashAsync(e, r) {
    return this.pendingArrays[e] = new Promise((n) => {
      r.arrayBuffer ? r.arrayBuffer().then((s) => {
        c(this, y).registerBlob(e, new Uint8Array(s)), this.hashesMTime[e] = this.currentMTime, n();
      }) : (c(this, y).registerBlob(e, r), this.hashesMTime[e] = this.currentMTime, n());
    }), this.pendingArrays[e];
  }
  updateAsync(e) {
    const r = Number(e);
    if (this._pendingUpdates.has(r))
      return this._pendingUpdates.get(r);
    const n = this._updateTail.then(() => (this._pendingUpdates.delete(r), $(this, z, xe).call(this, r)));
    return this._pendingUpdates.set(r, n), this._updateTail = n.catch(() => {
    }), n;
  }
  getState(e, r = !1) {
    const n = Number(e);
    return r && this.stateCache[n] ? this.stateCache[n] : c(this, y).get(n);
  }
  clearStateCache() {
    this.stateCache = {};
  }
  getStateValue(e, r = !1) {
    const n = Array.isArray(e) ? e : [e];
    let s = null;
    for (let i = 0; i < n.length; i++) {
      const a = n[i];
      i === 0 ? s = this.getState(a, r) : (s = s[a], s.Id && (s = this.getState(s.Id, r)));
    }
    return s;
  }
  getCanvasTarget(e) {
    const r = this.canvasTargets.get(Number(e));
    if (!r)
      throw new Error(
        `No canvas registered for render window ${e}. Call bindCanvas(renderWindowId, canvas) first.`
      );
    return r.target;
  }
  bindCanvas(e, r) {
    var u;
    const n = Number(e), s = typeof r == "string" ? document.getElementById(r) : r;
    if (!s)
      throw new Error(
        `bindCanvas: no canvas found for render window ${e}.`
      );
    let i;
    const a = (u = c(this, E)) == null ? void 0 : u.specialHTMLTargets;
    if (a)
      i = `!vtk-canvas-${n}`, a[i] = s;
    else if (s.id)
      i = `#${s.id}`;
    else
      throw new Error(
        `bindCanvas: this build does not expose specialHTMLTargets, so the canvas for render window ${e} must have an 'id'.`
      );
    return this.canvasTargets.set(n, { canvas: s, target: i }), it(s), i;
  }
  unbindCanvas(e) {
    var i;
    const r = Number(e), n = this.canvasTargets.get(r);
    if (!n)
      return;
    fe(n.canvas), this.boundRenderWindows.has(r) && (c(this, y).bindRenderWindow(r, ""), this.boundRenderWindows.delete(r));
    const s = (i = c(this, E)) == null ? void 0 : i.specialHTMLTargets;
    s && delete s[n.target], this.canvasTargets.delete(r);
  }
  async setSizeAsync(e, r, n) {
    const s = Number(e);
    this.renderWindowSizes[s] = [r, n];
    const i = this.canvasTargets.get(s);
    i != null && i.canvas && (i.canvas.width = r, i.canvas.height = n), this.boundRenderWindows.has(s) && (c(this, y).setSize(s, r, n), await c(this, y).render(s));
  }
  getVtkObject(e) {
    return this.vtk.getVtkObject(e);
  }
  get disposed() {
    return c(this, x);
  }
  dispose() {
    var r, n;
    if (c(this, x))
      return;
    T(this, x, !0), this.progressCallbacks.clear(), c(this, W).clear(), this.renderWindowIdsWithRunningEventLoops.forEach((s) => {
      c(this, y).stopEventLoop(s);
    }), this.renderWindowIdsWithRunningEventLoops.clear(), c(this, C).clear(), c(this, F).clear();
    const e = (r = c(this, E)) == null ? void 0 : r.specialHTMLTargets;
    this.canvasTargets.forEach(({ canvas: s, target: i }) => {
      fe(s), e && delete e[i];
    }), this.canvasTargets.clear(), this.boundRenderWindows.clear(), typeof ((n = c(this, y)) == null ? void 0 : n.delete) == "function" && c(this, y).delete(), T(this, y, null), T(this, E, null);
  }
  [Symbol.dispose]() {
    this.dispose();
  }
}
y = new WeakMap(), E = new WeakMap(), x = new WeakMap(), Y = new WeakMap(), W = new WeakMap(), L = new WeakMap(), C = new WeakMap(), F = new WeakMap(), z = new WeakSet(), // Synchronous Emscripten builds have one native main loop. A second render
// window's startEventLoop consequently fails even though its interactor is
// valid. Drive that interactor from the browser's animation loop instead.
// The pump is one-per-window and retires itself after stopEventLoop/dispose.
Ue = function(e, r) {
  if (c(this, C).has(e))
    return;
  c(this, C).add(e);
  const n = () => {
    var s;
    if (c(this, x) || !this.renderWindowIdsWithRunningEventLoops.has(e)) {
      c(this, C).delete(e);
      return;
    }
    try {
      const i = c(this, y).invoke(r, "ProcessEvents", []);
      (s = i == null ? void 0 : i.catch) == null || s.call(i, () => {
      });
    } catch {
    }
    requestAnimationFrame(n);
  };
  requestAnimationFrame(n);
}, xe = async function(e) {
  try {
    const r = await this.networkFetchStatus(e), n = [], s = [];
    r.interactor != null && c(this, F).set(Number(e), Number(r.interactor));
    const i = r.force_push || [];
    for (let o = 0; o < i.length; o++)
      delete this.stateMTimes[i[o]];
    r.ids.forEach(([o, d]) => {
      (!this.stateMTimes[o] || this.stateMTimes[o] < d) && s.push(o);
    }), r.hashes.forEach((o) => {
      this.hashesMTime[o] ? this.hashesMTime[o] = this.currentMTime : n.push(o);
    }), this.currentBlobs[e] = r.hashes, this.progressState = {
      active: !!(s.length + n.length),
      state: { current: 0, total: s.length },
      hash: { current: 0, total: n.length }
    }, this.emitProgress();
    const a = { states: [], hashes: [], batch: !1 };
    this.networkFetchBatch ? a.batch = this.fetchBatchAsync(s, n) : (a.states = s.map(
      (o) => this.fetchStateAsync(o)
    ), a.hashes = n.map((o) => this.fetchHashAsync(o))), r.cameras.forEach((o) => this.cameraIds.add(Number(o))), r.ignore_ids.forEach(
      (o) => c(this, y).unRegisterState(o)
    ), await Promise.all(a.hashes), await Promise.all(Object.values(this.pendingArrays));
    const u = await (a.batch ? a.batch : Promise.all(a.states));
    this.currentMTime++;
    const l = u.length;
    for (; u.length; ) {
      const o = u.pop();
      o && c(this, y).registerState(o);
    }
    if (l)
      try {
        c(this, y).updateObjectsFromStates();
        const o = Number(e);
        if (this.canvasTargets.has(o)) {
          if (this.boundRenderWindows.has(o) || c(this, y).bindRenderWindow(o, this.getCanvasTarget(o)) && this.boundRenderWindows.add(o), o in this.renderWindowSizes) {
            const [h, f] = this.renderWindowSizes[o];
            c(this, y).setSize(o, h, f);
          }
          await c(this, y).render(o);
        }
      } catch (o) {
        console.error("WASM update failed"), console.log(o);
      }
  } catch (r) {
    console.error("Error in update", r);
  } finally {
    this.progressState && (this.progressState.active = !1, this.emitProgress(), this.progressState = null);
  }
};
const X = /* @__PURE__ */ new Map(), G = /* @__PURE__ */ new Map();
function ot(t, e, r) {
  return `${t}::${e}::${r.rendering}::${r.exec}`;
}
const pe = "var specialHTMLTargets=[", ye = "var specialHTMLTargets=Module.specialHTMLTargets=[";
function ct(t) {
  const e = new TextDecoder().decode(t);
  return e.includes(ye) || !e.includes(pe) ? t : new TextEncoder().encode(e.replace(pe, ye)).buffer;
}
async function ge(t) {
  let e;
  try {
    e = await import(
      /* @vite-ignore */
      /* webpackIgnore: true */
      /* turbopackIgnore: true */
      t
    );
  } catch (n) {
    throw new Error(
      [
        `Could not import the WebAssembly glue module from "${t}".`,
        "Possible causes include:",
        "  - Incorrect or unreachable 'url'",
        "  - Wrong 'wasmBaseName' or missing/misnamed .mjs/.wasm files in the bundle",
        "  - Network or script loading failures (e.g., 404/500 responses)",
        "  - Content Security Policy (CSP) blocking module execution",
        "",
        "Next steps:",
        "  - Verify that the expected .mjs and .wasm files are present and accessible under 'url'",
        "  - Check the browser's Network/Console tabs for failed module requests or CSP errors."
      ].join(`
`),
      { cause: n }
    );
  }
  const r = e == null ? void 0 : e.default;
  if (typeof r != "function")
    throw new Error(
      `The module at "${t}" did not provide a default export factory function.`
    );
  return r;
}
async function ut(t) {
  const e = `${t.replace(/\/+$/, "")}/vtk-methods.json`;
  try {
    const r = await fetch(e);
    return r.ok ? Ke(await r.json()) : null;
  } catch {
    return null;
  }
}
async function ht(t, e, r, n) {
  if (e) {
    const a = await He(t), { js: u, wasm: l, manifests: o } = await Ve(a, n, r), d = Ee(ct(u.buffer), me.JAVASCRIPT);
    try {
      const h = await ge(d), f = o ? Ge(o) : null;
      return { factory: h, wasmFile: l, methodTable: f };
    } finally {
      Je(d);
    }
  }
  const s = await tt(t, r, n);
  if (s === null) {
    const a = ae(r, n).map((u) => `'${u}.mjs'`).join(" or ");
    throw new Error(
      [
        `Could not locate the WebAssembly glue module (${a}) under "${t}".`,
        "The file was missing, returned a non-OK response, or the server replied with an HTML document.",
        "",
        "Next steps:",
        "  - Verify that the expected .mjs and .wasm files are present and accessible under 'url'",
        "  - Check the browser's Network/Console tabs for failed module requests or CSP errors."
      ].join(`
`)
    );
  }
  return { factory: await ge(s), wasmFile: null, methodTable: await ut(t) };
}
async function lt(t, e, r, n, s) {
  try {
    const { factory: i, wasmFile: a, methodTable: u } = await ht(t, e, r, n), l = await i(Qe(n, a)), o = new dt(l, s, u);
    return G.set(s, o), o;
  } finally {
    X.delete(s);
  }
}
async function yt(t = {}) {
  const {
    url: e = "loaded-module",
    urlIsGzip: r = Ne,
    wasmBaseName: n = je,
    ...s
  } = t, i = Ze({ ...Oe, ...s });
  Xe(i);
  const a = ot(e, n, i);
  return G.has(a) ? G.get(a) : (X.has(a) || X.set(a, lt(e, r, n, i, a)), X.get(a));
}
var A, _, B, j, N, O, Z;
class dt {
  constructor(e, r, n = null) {
    m(this, O);
    m(this, A, null);
    m(this, _, null);
    m(this, B, null);
    m(this, j, !1);
    m(this, N, null);
    T(this, A, e), T(this, _, r), T(this, B, n);
  }
  get id() {
    return c(this, _);
  }
  get module() {
    return c(this, A);
  }
  get heapInterface() {
    return $(this, O, Z).call(this), c(this, N) || T(this, N, oe(c(this, A))), c(this, N);
  }
  isAsync() {
    var e;
    return typeof ((e = c(this, A)) == null ? void 0 : e.isAsync) == "function" && c(this, A).isAsync();
  }
  createStandaloneSession() {
    return $(this, O, Z).call(this), new st(new (c(this, A)).vtkStandaloneSession(), c(this, A), c(this, B));
  }
  createRemoteSession() {
    return $(this, O, Z).call(this), new at(new (c(this, A)).vtkRemoteSession(), c(this, A), c(this, B));
  }
  // Emscripten cannot reclaim a runtime's heap before page reload; disposing
  // individual sessions is what actually frees C++ memory.
  dispose() {
    c(this, j) || (T(this, j, !0), G.get(c(this, _)) === this && G.delete(c(this, _)), T(this, A, null));
  }
  [Symbol.dispose]() {
    this.dispose();
  }
}
A = new WeakMap(), _ = new WeakMap(), B = new WeakMap(), j = new WeakMap(), N = new WeakMap(), O = new WeakSet(), Z = function() {
  if (c(this, j))
    throw new Error("VtkWasmRuntime has been disposed.");
};
export {
  at as R,
  st as S,
  dt as V,
  pt as c,
  Ie as g,
  yt as l
};
