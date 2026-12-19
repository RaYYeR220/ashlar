// Reading the vendored conformance fixtures.
//
// The upstream files are LF-only. A Windows checkout with core.autocrlf=true rewrites them
// with CRLF, which changes the text inside multi-line string literals, so text files are
// read with CRLF folded back to LF.
import fs from "node:fs";
import path from "node:path";
import { FIXTURES_DIR } from "./paths.mjs";

export const readText = (file) => fs.readFileSync(file, "utf8").replace(/\r\n/g, "\n");

const dirs = (dir) =>
  fs
    .readdirSync(dir, { withFileTypes: true })
    .filter((d) => d.isDirectory())
    .map((d) => d.name)
    .sort();

/** Every case: { id: "area/NNN-name", files: { "input.oui": text, ... } }. */
export function fixtureCases() {
  const cases = [];
  for (const area of dirs(FIXTURES_DIR)) {
    for (const name of dirs(path.join(FIXTURES_DIR, area))) {
      const dir = path.join(FIXTURES_DIR, area, name);
      const files = Object.fromEntries(
        fs.readdirSync(dir).map((f) => [f, readText(path.join(dir, f))]),
      );
      cases.push({ id: `${area}/${name}`, files });
    }
  }
  return cases;
}
