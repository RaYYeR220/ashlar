// Summarize one program, for checking a single case by hand.
//
//   npm run summarize -- <file.oui | -> [--library=chat|playground|fixtures|<path>]
//                        [--chunking=whole|chars|random:<seed>|json:<chunks.json>] [--pretty]
//
// Prints one corpus record (see README). Without --library the standard library is chosen from
// the components the program calls. `-` reads the program from stdin.
import "./env.mjs";
import fs from "node:fs";
import { chooseStandardLibrary, loadLibrary, resolveLibraryId } from "./library.mjs";
import { perChar, randomChunks } from "./chunking.mjs";
import { stringify, summarizeStream } from "./summary.mjs";

const opts = {};
const files = [];
for (const a of process.argv.slice(2)) {
  const m = /^--([\w-]+)(?:=(.*))?$/.exec(a);
  if (m) opts[m[1]] = m[2] ?? true;
  else files.push(a);
}
if (files.length !== 1) {
  console.error("usage: npm run summarize -- <file.oui | -> [--library=..] [--chunking=..] [--pretty]");
  process.exit(2);
}

const text = fs.readFileSync(files[0] === "-" ? 0 : files[0], "utf8");
const library = opts.library ? resolveLibraryId(opts.library) : chooseStandardLibrary(text).id;
const chunking = String(opts.chunking ?? "whole");
let chunks;
if (chunking === "whole") chunks = [text];
else if (chunking === "chars") chunks = perChar(text);
else if (chunking.startsWith("random:")) chunks = randomChunks(text, Number(chunking.slice(7)) >>> 0);
else if (chunking.startsWith("json:")) chunks = JSON.parse(fs.readFileSync(chunking.slice(5), "utf8"));
else throw new Error(`unknown chunking ${chunking}`);

const { states, final, batch } = summarizeStream(loadLibrary(library), chunks);
let line =
  `{"id":${stringify(files[0])},"library":${stringify(library)},"chunks":${stringify(chunks)},` +
  `"states":[${states.map(stringify).join(",")}],"final":${stringify(final)}`;
if (stringify(batch) !== stringify(final)) line += `,"batch":${stringify(batch)}`;
line += "}";
console.log(opts.pretty ? JSON.stringify(JSON.parse(line), null, 2) : line);
