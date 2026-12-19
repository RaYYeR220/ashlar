// Generates the streamed-summary corpus: one JSONL record per streamed program.
//
//   npm run corpus                  everything (out/large/*.jsonl, out/sample.jsonl, out/manifest.json)
//   npm run corpus -- --only=harvest,programs     some sources only (manifest keeps the others' entries)
//   npm run corpus -- --scale=0.1   fewer generated programs, for a quick look
//
// Record: {"id", "library", "chunks", "states", "final"} and, only when the stream's end result
// differs from a batch parse of the joined chunks, "batch".
import "./env.mjs";
import fs from "node:fs";
import path from "node:path";
import { libWarnings } from "./env.mjs";
import { chooseStandardLibrary, loadLibrary, resolveLibraryId } from "./library.mjs";
import { LIBRARIES, TOOL_DIR } from "./paths.mjs";
import { fixtureCases, readText } from "./fixtures.mjs";
import { mergeStatements } from "@openuidev/lang-core";
import { compareCodePoints, stringify, summarizeStream } from "./summary.mjs";
import { perChar, randomChunks } from "./chunking.mjs";
import { hash32, rng } from "./rng.mjs";
import { mutate } from "./mutate.mjs";
import { generateProgram } from "./schema-gen.mjs";

const args = Object.fromEntries(
  process.argv.slice(2).map((a) => {
    const [k, v] = a.replace(/^--/, "").split("=");
    return [k, v ?? true];
  }),
);
const ONLY = args.only ? new Set(String(args.only).split(",")) : null;
const SCALE = args.scale ? Number(args.scale) : 1;
const SEED = "ashlar-reference-v1";

// Budgets. Character-level chunking costs O(n) records of O(n) size, so long programs only
// get random chunkings.
const CFG = {
  fixtures: { random: 20, mutants: Math.round(12 * SCALE), charLimit: Infinity },
  harvest: { random: 5, charLimit: 6000 },
  mutations: { perProgram: Math.max(1, Math.round(2 * SCALE)), random: 1, charLimit: 4000, minCoverage: 0.5 },
  schema: { perLibrary: Math.round(220 * SCALE), random: 1, charLimit: 4000 },
  programs: { random: 5, mutants: 2, charLimit: 8000 },
};

const OUT_DIR = path.join(TOOL_DIR, "out");
const LARGE_DIR = path.join(OUT_DIR, "large");
const PROGRAMS_DIR = path.join(TOOL_DIR, "programs");
// The committed sample's byte budget per source.
const SAMPLE_BUDGET = { fixtures: 1_200_000, harvest: 600_000, mutations: 600_000, schema: 400_000, programs: 200_000 };

fs.mkdirSync(LARGE_DIR, { recursive: true });

// ─── Records ───

function chunkings(id, text, { random, charLimit, extra = [] }) {
  const out = [...extra];
  if (Array.from(text).length <= charLimit) out.push(["chars", perChar(text)]);
  for (let k = 0; k < random; k++) out.push([`random-${k}`, randomChunks(text, hash32(`${SEED}|${id}|${k}`))]);
  return out;
}

class Writer {
  constructor(source) {
    this.source = source;
    this.file = path.join(LARGE_DIR, `${source}.jsonl`);
    this.fd = fs.openSync(this.file, "w");
    this.stats = { programs: 0, records: 0, states: 0, chunks: 0, bytes: 0, finalDiffersFromBatch: 0, exceptions: 0 };
    this.programIds = new Set();
    this.sample = [];
    this.errorCodes = {};
  }

  /** Stream `text` (or the given chunks) through every chunking and write one record each. */
  program(programId, libraryId, text, cfg, meta = {}) {
    const lib = loadLibrary(libraryId);
    if (!this.programIds.has(programId)) {
      this.programIds.add(programId);
      this.stats.programs++;
    }
    for (const [label, chunks] of chunkings(programId, text, cfg)) {
      const { states, final, batch } = summarizeStream(lib, chunks);
      const finalText = stringify(final);
      const batchText = stringify(batch);
      let line =
        `{"id":${stringify(`${programId}/${label}`)},"library":${stringify(libraryId)},` +
        `"chunks":${stringify(chunks)},"states":[${states.map(stringify).join(",")}],` +
        `"final":${finalText}`;
      if (batchText !== finalText) {
        line += `,"batch":${batchText}`;
        this.stats.finalDiffersFromBatch++;
      }
      line += "}\n";
      fs.writeSync(this.fd, line);
      const bytes = Buffer.byteLength(line);
      this.stats.records++;
      this.stats.states += states.length;
      this.stats.chunks += chunks.length;
      this.stats.bytes += bytes;
      for (const s of [...states, final]) if (s.exception) this.stats.exceptions++;
      for (const e of final.errors ?? []) this.errorCodes[e.code] = (this.errorCodes[e.code] ?? 0) + 1;
      if (meta.sample?.(label, bytes)) this.sample.push(line);
    }
  }

  close() {
    fs.closeSync(this.fd);
    return { file: path.relative(TOOL_DIR, this.file).split(path.sep).join("/"), ...this.stats, finalErrorCodes: sortKeys(this.errorCodes) };
  }
}

/** The id of a serialized record (its first member). */
const recordId = (line) => JSON.parse(line.slice(0, line.indexOf(',"library"')) + "}").id;

const sortKeys = (o) => Object.fromEntries(Object.entries(o).sort(([a], [b]) => compareCodePoints(a, b)));

/** Keep a record in the sample when it is small and its id hashes into the sampled share. */
const sampler = (id, share, maxBytes = 60_000) => (label, bytes) =>
  label !== "chars" && bytes <= maxBytes && hash32(`${SEED}|sample|${id}|${label}`) % share === 0;

// ─── Sources ───

const harvested = JSON.parse(fs.readFileSync(path.join(TOOL_DIR, "data", "harvested.json"), "utf8"));

function fixturePrograms() {
  const out = [];
  for (const { id, files } of fixtureCases()) {
    if (files["validation.json"]) continue;
    if (files["chunks.json"]) {
      const chunks = JSON.parse(files["chunks.json"]);
      out.push({ id: `fixture/${id}`, text: chunks.join(""), chunks });
    } else {
      out.push({ id: `fixture/${id}`, text: files["input.oui"] });
      if (files["patch.oui"] !== undefined)
        out.push({ id: `fixture/${id}/merged`, text: mergeStatements(files["input.oui"], files["patch.oui"]) });
    }
  }
  return out;
}

const mutationKinds = {};

function runFixtures(w) {
  const lib = LIBRARIES.fixtures;
  for (const p of fixturePrograms()) {
    const extra = p.chunks ? [["fixture", p.chunks]] : [];
    const sample = (label, bytes) => (label === "fixture" || label === "random-0") && bytes <= 100_000;
    w.program(p.id, lib, p.text, { ...CFG.fixtures, extra }, { sample });
  }
}

function runFixtureMutations(w) {
  const lib = loadLibrary(LIBRARIES.fixtures);
  for (const p of fixturePrograms()) {
    const r = rng(hash32(`${SEED}|mutate|${p.id}`));
    for (let k = 0; k < CFG.fixtures.mutants; k++) {
      const m = mutate(p.text, r, { root: lib.root, maxLong: 1500 });
      if (!m) continue;
      for (const kind of m.kinds) mutationKinds[kind] = (mutationKinds[kind] ?? 0) + 1;
      const id = `mutation/${p.id}/${k}:${m.kinds.join("+")}`;
      w.program(id, LIBRARIES.fixtures, m.text, { random: 1, charLimit: CFG.mutations.charLimit }, { sample: sampler(id, 40) });
    }
  }
}

function runHarvest(w) {
  for (const p of harvested.programs) {
    const id = `harvest/${p.id}`;
    w.program(id, p.library, p.text, CFG.harvest, { sample: sampler(id, 30) });
  }
}

function runMutations(w) {
  for (const p of harvested.programs) {
    if (p.coverage < CFG.mutations.minCoverage) continue;
    const lib = loadLibrary(p.library);
    const r = rng(hash32(`${SEED}|mutate|${p.id}`));
    for (let k = 0; k < CFG.mutations.perProgram; k++) {
      const m = mutate(p.text, r, { root: lib.root });
      if (!m) continue;
      for (const kind of m.kinds) mutationKinds[kind] = (mutationKinds[kind] ?? 0) + 1;
      const id = `mutation/harvest/${p.id}/${k}:${m.kinds.join("+")}`;
      w.program(id, p.library, m.text, CFG.mutations, { sample: sampler(id, 120) });
    }
  }
  runFixtureMutations(w);
}

function runSchema(w) {
  for (const key of ["chat", "playground"]) {
    const lib = loadLibrary(LIBRARIES[key]);
    const r = rng(hash32(`${SEED}|schema|${key}`));
    for (let k = 0; k < CFG.schema.perLibrary; k++) {
      const id = `schema/${key}/${String(k).padStart(4, "0")}`;
      w.program(id, LIBRARIES[key], generateProgram(lib, r), CFG.schema, { sample: sampler(id, 60) });
    }
  }
}

/** Library of a program in programs/: sidecar <name>.json {library}, a filename prefix, else by components. */
function programLibrary(file, sidecar) {
  if (sidecar?.library) return resolveLibraryId(sidecar.library);
  const prefix = /^(chat|playground|fixtures)__/.exec(path.basename(file))?.[1];
  if (prefix) return resolveLibraryId(prefix);
  return chooseStandardLibrary(readText(file)).id;
}

function runPrograms(w) {
  if (!fs.existsSync(PROGRAMS_DIR)) return;
  const files = fs
    .readdirSync(PROGRAMS_DIR, { recursive: true })
    .map(String)
    .filter((f) => f.endsWith(".oui"))
    .sort(compareCodePoints);
  for (const rel of files) {
    const file = path.join(PROGRAMS_DIR, rel);
    const sidecarFile = file.replace(/\.oui$/, ".json");
    const sidecar = fs.existsSync(sidecarFile) ? JSON.parse(fs.readFileSync(sidecarFile, "utf8")) : null;
    const library = programLibrary(file, sidecar);
    // Program files keep their exact bytes; a sidecar may carry the chunks as they were streamed.
    const text = fs.readFileSync(file, "utf8");
    const id = `programs/${rel.split(path.sep).join("/").replace(/\.oui$/, "")}`;
    const extra = Array.isArray(sidecar?.chunks) ? [["recorded", sidecar.chunks]] : [];
    w.program(id, library, text, { ...CFG.programs, extra }, { sample: sampler(id, 10) });
    const lib = loadLibrary(library);
    const r = rng(hash32(`${SEED}|mutate|${id}`));
    for (let k = 0; k < CFG.programs.mutants; k++) {
      const m = mutate(text, r, { root: lib.root });
      if (!m) continue;
      w.program(`mutation/${id}/${k}:${m.kinds.join("+")}`, library, m.text, CFG.mutations);
    }
  }
}

const SOURCES = {
  fixtures: runFixtures,
  harvest: runHarvest,
  mutations: runMutations,
  schema: runSchema,
  programs: runPrograms,
};

// ─── Run ───

const manifestFile = path.join(OUT_DIR, "manifest.json");
const previous = fs.existsSync(manifestFile) ? JSON.parse(fs.readFileSync(manifestFile, "utf8")) : null;
const sources = { ...(previous?.sources ?? {}) };
// Sample lines of the sources this run does not regenerate come from the previous sample file.
const samples = {};
if (previous?.sampleIds && fs.existsSync(path.join(OUT_DIR, "sample.jsonl"))) {
  const old = new Map(
    readText(path.join(OUT_DIR, "sample.jsonl"))
      .split("\n")
      .filter(Boolean)
      .map((l) => [recordId(l), l + "\n"]),
  );
  for (const [name, ids] of Object.entries(previous.sampleIds)) samples[name] = ids.map((id) => old.get(id)).filter(Boolean);
}
const t0 = Date.now();

for (const [name, run] of Object.entries(SOURCES)) {
  if (ONLY && !ONLY.has(name)) continue;
  const t = Date.now();
  const w = new Writer(name);
  const warnings = libWarnings.count;
  run(w);
  sources[name] = { ...w.close(), langCoreWarnings: libWarnings.count - warnings };
  const seconds = Math.round((Date.now() - t) / 100) / 10;
  if (name === "mutations") sources[name].mutationKinds = sortKeys(mutationKinds);
  samples[name] = w.sample;
  const s = sources[name];
  console.log(`${name}: ${s.programs} programs, ${s.records} records, ${s.states} states, ${(s.bytes / 1e6).toFixed(1)} MB, ${seconds}s`);
}

// The committed sample: a deterministic selection of small records from every source.
let sampleBytes = 0;
const sampleLines = [];
const sampleIds = {};
for (const name of Object.keys(SOURCES)) {
  sampleIds[name] = [];
  let used = 0;
  for (const line of samples[name] ?? []) {
    const bytes = Buffer.byteLength(line);
    if (used + bytes > SAMPLE_BUDGET[name]) continue;
    sampleLines.push(line);
    sampleIds[name].push(recordId(line));
    used += bytes;
  }
  sampleBytes += used;
}
fs.writeFileSync(path.join(OUT_DIR, "sample.jsonl"), sampleLines.join(""));

const pkg = (name) =>
  JSON.parse(fs.readFileSync(path.join(TOOL_DIR, "node_modules", ...name.split("/"), "package.json"), "utf8")).version;
const totals = Object.values(sources).reduce(
  (t, s) => ({ programs: t.programs + s.programs, records: t.records + s.records, states: t.states + s.states, bytes: t.bytes + s.bytes }),
  { programs: 0, records: 0, states: 0, bytes: 0 },
);
const manifest = {
  generator: {
    "@openuidev/lang-core": pkg("@openuidev/lang-core"),
    zod: pkg("zod"),
    node: process.versions.node,
    icu: process.versions.icu,
    collationLocale: "en-US",
    seed: SEED,
    harvestedFrom: `${harvested.source}@${harvested.commit}`,
  },
  totals,
  sample: { file: "out/sample.jsonl", records: sampleLines.length, bytes: sampleBytes },
  sources: sortKeys(sources),
  sampleIds,
};
fs.writeFileSync(manifestFile, JSON.stringify(manifest, null, 2) + "\n");
console.log(
  `total: ${totals.programs} programs, ${totals.records} records, ${totals.states} states, ` +
    `${(totals.bytes / 1e9).toFixed(2)} GB in out/large; sample ${sampleLines.length} records ` +
    `(${(sampleBytes / 1e6).toFixed(2)} MB); ${Math.round((Date.now() - t0) / 1000)}s`,
);
