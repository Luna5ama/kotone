import { build } from "esbuild";
import { join } from "node:path";
import { readFile, writeFile } from "node:fs/promises";

const dir = process.argv[2];
await build({
  entryPoints: ["player.js"],
  bundle: true,
  minify: true,
  format: "esm",
  target: "es2023",
  outfile: join(dir, "player.js"),
  external: ["./kotone.js"],
});
const notices = [];
for (const name of ["three", "lucide", "midi-file"]) {
  const license = name === "midi-file" ? "LICENSE.md" : "LICENSE";
  notices.push(name + "\n" + (await readFile(join("node_modules", name, license), "utf8")));
}
await writeFile(join(dir, "NOTICES.txt"), notices.join("\n\n"));
