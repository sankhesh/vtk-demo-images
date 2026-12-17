// Browser features the viewer detects that TypeScript's DOM library does not declare yet.

declare namespace WebAssembly {
  // JavaScript Promise Integration, which the VTK.wasm build needs on both backends.
  const Suspending: (new (fn: Function) => unknown) | undefined;
  const promising: ((fn: Function) => Function) | undefined;
}

interface Navigator {
  // The Network Information API, in Chromium-based browsers only.
  readonly connection?: { readonly saveData?: boolean };
}
