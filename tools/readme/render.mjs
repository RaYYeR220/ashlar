// Fills every number in the Markdown docs from results/*.json, so no figure is typed by hand.
//
// A number in a doc is written as <!--n:key-->value<!--/n-->. Running this script replaces
// each value with the current one; `--check` exits non-zero if any doc is out of date.
//
//   node tools/readme/render.mjs          rewrite README.md, JUDGES.md, CLAIMS.md in place
//   node tools/readme/render.mjs --check  fail if any of them is stale (for CI)

import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const docs = ["README.md", "JUDGES.md", "CLAIMS.md", "unreal/README.md", "core/README.md"];

const load = (name) => {
  const text = fs.readFileSync(path.join(repo, "results", `${name}.json`), "utf8");
  return JSON.parse(text.replace(/^\uFEFF/, ""));
};

const int = (n) => Math.round(n).toLocaleString("en-US");
const micros = (n) => (n < 10 ? n.toFixed(1) : int(n));
const usd = (n) => `$${n.toFixed(3)}`;

function values() {
  const conformance = load("conformance");
  const differential = load("differential");
  const llmDiff = load("differential-llm");
  const prompts = load("prompts");
  const coverage = load("coverage");
  const streaming = load("streaming");
  const tests = load("unreal-tests");
  const capture = load("llm-capture");
  const bench = load("bench");
  const install = load("install-test");

  const chat = bench.programs.find((p) => p.render) ?? bench.programs[0];

  return {
    "conformance.l1": `${conformance.level1.passed}/${conformance.level1.total}`,
    "conformance.l2": `${conformance.level2.passed}/${conformance.level2.total}`,
    "conformance.validation": `${conformance.validation.passed}/${conformance.validation.total}`,
    "diff.states": int(differential.states + llmDiff.states),
    "diff.streams": int(differential.programs + llmDiff.programs),
    "diff.mismatches": int(differential.mismatches + llmDiff.mismatches),
    "diff.structural.states": int(differential.states),
    "diff.llm.states": int(llmDiff.states),
    "prompts.passed": `${prompts.passed}/${prompts.cases}`,
    "coverage.components": `${coverage.renderedNatively}/${coverage.components}`,
    "coverage.enums": `${coverage.enumValuesExercised}/${coverage.enumValuesTotal}`,
    "coverage.props": `${coverage.propsReadWhileRendering}/${coverage.propsTotal}`,
    "streaming.programs": int(streaming.programs),
    "streaming.chunks": int(streaming.chunks),
    "streaming.widgets": int(streaming.widgetsCreated),
    "streaming.recreations": int(streaming.recreations),
    "streaming.mismatches": int(streaming.mismatches),
    "streaming.reconcile.median": micros(streaming.timing.reconcileMedianMicros),
    "streaming.reconcile.p99": micros(streaming.timing.reconcileP99Micros),
    "bench.parse.median": micros(chat.parse.medianUs),
    "bench.render.median": micros(chat.render.medianUs),
    "tests.unreal": `${tests.succeeded}/${tests.total}`,
    "install.tests": `${install.testsPassed}/${install.testsRun}`,
    "install.bp.tests": `${install.blueprintOnly.testsPassed}/${install.blueprintOnly.testsRun}`,
    "capture.calls": int(capture.calls),
    "capture.valid": `${capture.validPct}%`,
    "capture.spend": usd(capture.spendUsd),
    "capture.ttft": int(capture.ttftMsMedian),
  };
}

const MARK = /<!--n:([\w.]+)-->([\s\S]*?)<!--\/n-->/g;

const check = process.argv.includes("--check");
const v = values();
let stale = 0;
for (const doc of docs) {
  const file = path.join(repo, doc);
  if (!fs.existsSync(file)) continue;
  const before = fs.readFileSync(file, "utf8");
  const after = before.replace(MARK, (whole, key) => {
    if (!(key in v)) throw new Error(`${doc}: unknown number key "${key}"`);
    return `<!--n:${key}-->${v[key]}<!--/n-->`;
  });
  if (after !== before) {
    stale++;
    if (!check) fs.writeFileSync(file, after);
    console.log(`${check ? "stale" : "updated"}: ${doc}`);
  }
}
if (check && stale) process.exit(1);
