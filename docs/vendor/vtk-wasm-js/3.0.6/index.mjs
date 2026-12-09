import { l as a } from "./runtime-BYwkDzY4.mjs";
import { R as l, S as f, V as m } from "./runtime-BYwkDzY4.mjs";
let r, t;
if (typeof window < "u") {
  const e = document.querySelector("#vtk-wasm");
  if (e) {
    const s = e.dataset.url || ".", o = JSON.parse(e.dataset.config || "{}");
    r = a({ url: s, ...o }).then((n) => (t = n.createStandaloneSession(), t.vtk));
  }
}
export {
  l as RemoteSession,
  f as StandaloneSession,
  m as VtkWasmRuntime,
  a as loadAsync,
  r as ready,
  t as session
};
