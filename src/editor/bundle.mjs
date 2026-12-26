// Bundle the plug-in panel into one HTML file. CMake embeds it in Kotone.vst3.
import { build } from "esbuild";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { mkdir, writeFile } from "node:fs/promises";

const here = dirname(fileURLToPath(import.meta.url));
const out = process.argv[2] ?? join(here, "../../build/editor.html");
const result = await build({
  absWorkingDir: here,
  entryPoints: ["main.jsx"],
  bundle: true,
  loader: { ".css": "text" },
  minify: true,
  write: false,
  jsx: "automatic",
  define: { "process.env.NODE_ENV": '"production"' },
  // The oldest WebView2 Runtime accepted by the SDK in CMakeLists.txt.
  target: "chrome131",
  legalComments: "none",
});
const code = result.outputFiles[0].text.replaceAll("</script", "<\\/script");
await mkdir(dirname(out), { recursive: true });
await writeFile(
  out,
  `<!doctype html><html><head><meta charset="utf-8"><title>Kotone</title>` +
    `<style>html,body,#root{height:100%;margin:0;overflow:hidden}body{user-select:none}</style>` +
    `</head><body><div id="root"></div><script>${code}</script></body></html>`,
);
