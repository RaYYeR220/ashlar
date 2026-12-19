// Checks the corpus files: every line parses, has one state per chunk, is in canonical form,
// and every Nth record re-streams to exactly the same states and final summary.
//
//   npm run verify                 out/sample.jsonl and out/large/*.jsonl, re-streams 1 in 50
//   npm run verify -- --every=1 out/sample.jsonl
import "./env.mjs";
import fs from "node:fs";
import path from "node:path";
import readline from "node:readline";
import { loadLibrary } from "./library.mjs";
import { TOOL_DIR } from "./paths.mjs";
import { stringify, summarizeStream } from "./summary.mjs";

const opts = {};
const files = [];
for (const a of process.argv.slice(2)) {
  const m = /^--([\w-]+)(?:=(.*))?$/.exec(a);
  if (m) opts[m[1]] = m[2] ?? true;
  else files.push(a);
}
const EVERY = Number(opts.every ?? 50);
if (!files.length) {
  files.push(path.join(TOOL_DIR, "out", "sample.jsonl"));
  const large = path.join(TOOL_DIR, "out", "large");
  if (fs.existsSync(large))
    files.push(...fs.readdirSync(large).filter((f) => f.endsWith(".jsonl")).sort().map((f) => path.join(large, f)));
}

let bad = 0;
for (const file of files) {
  let records = 0;
  let restreamed = 0;
  let failures = 0;
  const rl = readline.createInterface({ input: fs.createReadStream(file), crlfDelay: Infinity });
  for await (const line of rl) {
    if (!line) continue;
    const fail = (why) => {
      failures++;
      if (failures <= 5) console.log(`  ${path.basename(file)}: ${why}`);
    };
    let r;
    try {
      r = JSON.parse(line);
    } catch {
      fail(`line ${records + 1} is not JSON`);
      continue;
    }
    records++;
    if (!Array.isArray(r.chunks) || r.states.length !== r.chunks.length) fail(`${r.id}: states do not match chunks`);
    // Canonical form: the line holds exactly the canonical text of each summary. (Comparing
    // with JSON.stringify of the parsed value would not do: JS puts integer-like keys first.)
    const states = `"states":[${r.states.map(stringify).join(",")}]`;
    const final = `"final":${stringify(r.final)}`;
    if (!line.includes(states) || !line.includes(final) || (r.batch && !line.includes(`"batch":${stringify(r.batch)}`)))
      fail(`${r.id}: summary not in canonical form`);
    if (records % EVERY === 0) {
      restreamed++;
      const again = summarizeStream(loadLibrary(r.library), r.chunks);
      const same =
        `"states":[${again.states.map(stringify).join(",")}]` === states &&
        `"final":${stringify(again.final)}` === final &&
        stringify(again.batch) === stringify(r.batch ?? r.final);
      if (!same) fail(`${r.id}: re-streaming gives a different result`);
    }
  }
  bad += failures;
  console.log(`${path.relative(TOOL_DIR, file)}: ${records} records, ${restreamed} re-streamed, ${failures} problems`);
}
process.exit(bad ? 1 : 0);
