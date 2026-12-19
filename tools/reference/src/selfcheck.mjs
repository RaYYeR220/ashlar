// Runs every Level 1 case of spec/fixtures/1.0 through the canonical summary and compares it
// with the case's expected.json by the fixtures README comparison rules. Program cases are
// checked as a batch parse and streamed (the case's own chunks, one chunk per character, and
// 20 random chunkings), each after the stream ends.
//
//   npm run selfcheck            all cases
//   npm run selfcheck -- -v      also print every check that ran
import "./env.mjs";
import { isDeepStrictEqual } from "node:util";
import { jsonToOpenUI, mergeStatements, parseStructuredRules, validate } from "@openuidev/lang-core";
import { loadLibrary } from "./library.mjs";
import { LIBRARIES } from "./paths.mjs";
import { fixtureCases } from "./fixtures.mjs";
import { evaluateResult, stringify, summarizeStream, summarizeText } from "./summary.mjs";
import { perChar, randomChunks } from "./chunking.mjs";
import { hash32 } from "./rng.mjs";

const verbose = process.argv.includes("-v");
const lib = loadLibrary(LIBRARIES.fixtures);

const json = (v) => (v === undefined ? v : JSON.parse(JSON.stringify(v)));
const same = (a, b) => isDeepStrictEqual(json(a), json(b));

/** Each expected entry claims its own actual entry that agrees on the keys it lists. */
function claims(expected, actual) {
  const pool = [...actual];
  return [...expected]
    .sort((a, b) => Object.keys(b).length - Object.keys(a).length)
    .every((e) => {
      const i = pool.findIndex((a) => Object.entries(e).every(([k, v]) => same(v, a[k] ?? null)));
      return i !== -1 && pool.splice(i, 1).length === 1;
    });
}

const asSet = (xs) => (Array.isArray(xs) ? [...new Set(xs)].sort() : xs);
const COMPARE = {
  root: same,
  errors: (w, g) => w.length === g.length && claims(w, g),
  unresolved: (w, g) => same(asSet(w), asSet(g)),
  orphans: (w, g) => same(asSet(w), asSet(g)),
  incomplete: same,
  state: same,
  statements: same,
  errorObjects: (w, g) => claims(w, g),
};
const OPTIONAL = ["state", "statements", "errorObjects"];

/** Compare a written summary (parsed back from its canonical text) with expected.json. */
function diff(expected, summary, statements) {
  const actual = { ...JSON.parse(stringify(summary)), statements };
  if (actual.exception) return [`lang-core threw (${actual.exception}: ${actual.name})`];
  return Object.entries(COMPARE)
    .filter(([k, ok]) => (k in expected || !OPTIONAL.includes(k)) && !ok(expected[k], actual[k]))
    .map(([k]) => `${k}: expected ${JSON.stringify(expected[k])}, got ${JSON.stringify(actual[k])}`);
}

function roundtrip(id, expected, text) {
  if (!id.includes("-roundtrip-")) return [];
  const { tree } = evaluateResult(lib.parse(text), lib);
  if (!tree) return [];
  const again = JSON.parse(stringify(summarizeText(lib, jsonToOpenUI(tree, lib.library)))).root;
  return same(again, expected.root) ? [] : [`roundtrip: parses to ${JSON.stringify(again)}`];
}

function runProgram(id, files) {
  const expected = JSON.parse(files["expected.json"]);
  const out = [];
  const record = (label, diffs) => {
    if (verbose) console.log(`  ${diffs.length ? "FAIL" : "ok  "} ${id} ${label}`);
    out.push(...diffs.map((d) => `${label}: ${d}`));
  };

  let text;
  let statements;
  const chunkings = [];
  if (files["chunks.json"]) {
    const chunks = JSON.parse(files["chunks.json"]);
    text = chunks.join("");
    chunkings.push(["fixture chunks", chunks]);
  } else if (files["patch.oui"] !== undefined) {
    text = mergeStatements(files["input.oui"], files["patch.oui"]);
    statements = text.split("\n").flatMap((l) => /^(\$?\w+)\s*=(?!=)/.exec(l)?.[1] ?? []);
  } else {
    text = files["input.oui"];
  }

  record("batch", [...diff(expected, summarizeText(lib, text), statements), ...roundtrip(id, expected, text)]);

  chunkings.push(["per-char", perChar(text)]);
  for (let k = 0; k < 20; k++) chunkings.push([`random#${k}`, randomChunks(text, hash32(`${id}#${k}`))]);
  for (const [label, chunks] of chunkings) {
    const { final } = summarizeStream(lib, chunks);
    record(`streamed (${label})`, diff(expected, final, statements));
  }
  return out;
}

function runValidation(files) {
  const { cases } = JSON.parse(files["validation.json"]);
  return cases.flatMap(({ rules, value, valid }, i) => {
    const error = validate(value, parseStructuredRules(rules));
    if ((error === undefined) === valid) return [];
    return [`case ${i} ${JSON.stringify(rules)} ${JSON.stringify(value)}: got ${JSON.stringify(error)}`];
  });
}

let pass = 0;
let fail = 0;
for (const { id, files } of fixtureCases()) {
  const diffs = files["validation.json"] ? runValidation(files) : runProgram(id, files);
  if (diffs.length) {
    fail++;
    console.log(`FAIL ${id}\n    ${diffs.join("\n    ")}`);
  } else {
    pass++;
    if (verbose) console.log(`pass ${id}`);
  }
}
console.log(`\nselfcheck: ${pass}/${pass + fail} fixture cases pass`);
process.exit(fail ? 1 : 0);
