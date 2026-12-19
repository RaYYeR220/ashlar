// Checks every capture with the reference oracle (lang-core 1.3.1) and writes the statistics.
//
//   node src/validate.mjs [--model=<id>] [--write]     --write -> ../../results/llm-capture.json
//
// A capture is valid when the summary after the stream ends has no error at all (parser or
// runtime), and renders when that summary has a root. The stream is replayed with the recorded
// deltas, so the summary is the one a renderer shows once the last delta has arrived.
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { CAPTURE_DIR, OUT_DIR, REPO_DIR, check, readJson } from "./lib.mjs";

const args = Object.fromEntries(process.argv.slice(2).map((a) => {
  const [k, ...v] = a.replace(/^--/, "").split("=");
  return [k, v.length ? v.join("=") : true];
}));

const median = (xs) => {
  const s = xs.filter((x) => Number.isFinite(x)).sort((a, b) => a - b);
  if (!s.length) return null;
  const m = s.length >> 1;
  return s.length % 2 ? s[m] : (s[m - 1] + s[m]) / 2;
};
const round = (x, d = 1) => (x == null ? null : Math.round(x * 10 ** d) / 10 ** d);
const pct = (n, d) => (d ? round((100 * n) / d, 1) : null);
const bump = (o, k, n = 1) => ((o[k] = (o[k] ?? 0) + n), o);
const sorted = (o) => Object.fromEntries(Object.entries(o).sort((a, b) => b[1] - a[1] || (a[0] < b[0] ? -1 : 1)));

export function loadCaptures(model) {
  return fs
    .readdirSync(CAPTURE_DIR)
    .filter((f) => f.endsWith(".json"))
    .sort()
    .map((f) => readJson(path.join(CAPTURE_DIR, f)))
    .filter((c) => !model || c.model === model);
}

/** Oracle verdict for one capture. */
export function verdict(c) {
  const r = check(c.library, c.chunks);
  const tokens = c.usage?.completion_tokens ?? null;
  const streamMs = c.deltaTimesMs.length > 1 ? c.totalMs - c.deltaTimesMs[0] : null;
  return {
    id: c.id,
    valid: r.errors.length === 0,
    rootRendered: r.rootRendered,
    rootType: r.rootType,
    errorCodes: r.errors.map((e) => e.code),
    unresolved: r.final.unresolved ?? [],
    incomplete: !!r.final.incomplete,
    fenced: c.chunks.join("").includes("```"),
    states: r.states,
    tokensPerSecond: tokens && streamMs ? tokens / (streamMs / 1000) : null,
    final: r.final,
  };
}

function stats(captures) {
  const vs = captures.map((c) => ({ c, v: verdict(c) }));
  const errorCodes = {};
  const errorCodesByCapture = {};
  const finishReasons = {};
  const byLibrary = {};
  for (const { c, v } of vs) {
    for (const code of v.errorCodes) bump(errorCodes, code);
    for (const code of new Set(v.errorCodes)) bump(errorCodesByCapture, code);
    bump(finishReasons, c.finishReason ?? "none");
    const b = (byLibrary[c.library] ??= { calls: 0, valid: 0, rootRendered: 0 });
    b.calls++;
    b.valid += v.valid;
    b.rootRendered += v.rootRendered;
  }
  for (const b of Object.values(byLibrary)) {
    b.validPct = pct(b.valid, b.calls);
    b.rootRenderedPct = pct(b.rootRendered, b.calls);
  }
  const n = vs.length;
  return {
    calls: n,
    validPct: pct(vs.filter((x) => x.v.valid).length, n),
    rootRenderedPct: pct(vs.filter((x) => x.v.rootRendered).length, n),
    withErrors: vs.filter((x) => !x.v.valid).length,
    fencedPct: pct(vs.filter((x) => x.v.fenced).length, n),
    incompleteAtEnd: vs.filter((x) => x.v.incomplete).length,
    errorCodes: sorted(errorCodes),
    errorCodesByCapture: sorted(errorCodesByCapture),
    finishReasons: sorted(finishReasons),
    byLibrary,
    ttftMsMedian: round(median(captures.map((c) => c.ttftMs)), 0),
    tokensPerSecondMedian: round(median(vs.map((x) => x.v.tokensPerSecond)), 0),
    deltasPerCallMedian: median(captures.map((c) => c.chunks.length)),
    charsPerDeltaMedian: round(median(captures.flatMap((c) => c.chunks.map((s) => s.length))), 1),
    completionTokensMedian: median(captures.map((c) => c.usage?.completion_tokens)),
    promptTokensMedian: median(captures.map((c) => c.usage?.prompt_tokens)),
    spendUsd: round(captures.reduce((s, c) => s + (c.costUsd ?? 0), 0), 4),
    failures: vs.filter((x) => !x.v.valid).map((x) => ({ id: x.v.id, errors: x.v.errorCodes, rootRendered: x.v.rootRendered, finishReason: x.c.finishReason })),
  };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const captures = loadCaptures(args.model);
  const models = [...new Set(captures.map((c) => c.model))].sort();
  const perModel = Object.fromEntries(models.map((m) => [m, stats(captures.filter((c) => c.model === m))]));
  for (const [m, s] of Object.entries(perModel)) {
    console.log(
      `${m}: ${s.calls} calls, valid ${s.validPct}%, root ${s.rootRenderedPct}%, ttft ${s.ttftMsMedian}ms, ` +
        `${s.tokensPerSecondMedian} tok/s, $${s.spendUsd}, errors ${JSON.stringify(s.errorCodes)}, finish ${JSON.stringify(s.finishReasons)}`,
    );
  }
  if (args.write) {
    const ledger = fs.existsSync(path.join(OUT_DIR, "ledger.jsonl"))
      ? fs.readFileSync(path.join(OUT_DIR, "ledger.jsonl"), "utf8").split("\n").filter(Boolean).map((l) => JSON.parse(l))
      : [];
    const all = stats(captures);
    delete all.failures;
    const result = {
      generatedBy: "tools/llm-capture/src/validate.mjs",
      oracle: "@openuidev/lang-core 1.3.1 (tools/reference)",
      endpoint: "Venice (OpenAI-compatible), streaming, max_tokens 1500, temperature 0.7, reasoning off",
      librarySpecs: "spec/libraries/openui-chat.spec.json, spec/libraries/openui-playground.spec.json (@openuidev/react-ui 0.20.7)",
      systemPromptNote:
        "The captures were generated with the earlier system prompts in tools/llm-capture/system-prompts/ (built from the " +
        "LibrarySpecs before react-ui 0.20.7, without the official examples and rules that name the newer components); " +
        "validity is checked against the current specs.",
      models,
      calls: ledger.length,
      captures: captures.length,
      spendUsd: round(ledger.reduce((s, l) => s + (l.costUsd ?? 0), 0), 4),
      ...all,
      perModel,
    };
    const file = path.join(REPO_DIR, "results", "llm-capture.json");
    fs.writeFileSync(file, JSON.stringify(result, null, 2) + "\n");
    console.log(`wrote ${path.relative(REPO_DIR, file)}`);
  }
}
