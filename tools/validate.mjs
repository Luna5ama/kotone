import {readFileSync} from "node:fs";
const module = new WebAssembly.Module(readFileSync(0));
if (WebAssembly.Module.imports(module).length)
  throw Error("Link all DSP dependencies into the Wasm module");
const exports = WebAssembly.Module.exports(module);
for (const [name, kind] of [["memory","memory"],["__heap_base","global"],["kotone_v1","function"]])
  if (!exports.some(e => e.name === name && e.kind === kind))
    throw Error("Missing Wasm export " + name);
