// The canonical summary of a parse result, ported 1:1 from the official conformance runner
// (packages/lang-core/src/__tests__/conformance.test.ts in thesysdev/openui) and made
// deterministic for diffing:
//
//   - every object's keys are sorted by Unicode code point (the same order as UTF-8 bytes),
//   - `unresolved` and `orphans` are de-duplicated and sorted the same way,
//   - `errors` and `errorObjects` are sorted by statementId, then code (then the other fields),
//     with a missing statementId sorting first,
//   - absent optional fields are written as null, never left out.
//
// Values first go through JSON (as the official runner's comparison does), so `undefined`
// object members disappear, `undefined`/NaN/Infinity in arrays become null and -0 becomes 0.
import "./env.mjs";
import { createStore, evaluate, evaluateRoot } from "@openuidev/lang-core";

// ─── Summary (fixtures README, "How the tree is summarized") ───

function summarizeAction(s, ev, actionParams) {
  switch (s.type) {
    case "continue_conversation":
      return {
        action: "ToAssistant",
        args: s.context == null ? [s.message] : [s.message, s.context],
      };
    case "open_url":
      return { action: "OpenUrl", args: [s.url] };
    case "set":
      return { action: "Set", args: [s.target, ev(s.valueAST) ?? null] };
    case "reset":
      return { action: "Reset", args: s.targets };
    case "run":
      return { action: "Run", args: [s.statementId] };
    default: {
      const params = s.params ?? {};
      const keys = actionParams[s.name] ?? Object.keys(params);
      return { action: s.name, args: keys.map((k) => summarize(params[k], ev, actionParams)) };
    }
  }
}

function summarize(v, ev, actionParams) {
  if (v == null || typeof v !== "object") return v ?? null;
  if (Array.isArray(v)) return v.map((x) => summarize(x, ev, actionParams));
  const o = v;
  if (o.type === "element") {
    const props = Object.entries(o.props)
      .map(([k, pv]) => [k, summarize(pv, ev, actionParams)])
      .filter(([, s]) => s !== null);
    return { type: o.typeName, props: Object.fromEntries(props) };
  }
  if (Array.isArray(o.steps))
    return { actions: o.steps.map((s) => summarizeAction(s, ev, actionParams)) };
  if (o.__reactive === "assign") return { $binding: o.target };
  return Object.fromEntries(Object.entries(o).map(([k, pv]) => [k, summarize(pv, ev, actionParams)]));
}

const json = (v) => (v === undefined ? v : JSON.parse(JSON.stringify(v)));

/**
 * The official runner's `evaluateResult`: evaluate the tree at the given point. No query has
 * returned, so a query reads its defaults and a mutation is idle. The state store is fresh for
 * every call, initialized with the result's state defaults only.
 */
export function evaluateResult(result, lib) {
  const store = createStore();
  store.initialize(result.stateDeclarations ?? {}, {});
  const ctx = {
    getState: (name) => store.get(name) ?? null,
    resolveRef: (name) => {
      const q = result.queryStatements.find((s) => s.statementId === name);
      if (q) return q.defaultsAST ? evaluate(q.defaultsAST, ctx) : null;
      const m = result.mutationStatements.some((s) => s.statementId === name);
      return m ? { status: "idle", data: null, error: null } : null;
    },
    functions: lib.functions,
    actions: lib.actions,
  };
  const runtimeErrors = [];
  const tree = evaluateRoot(result, { ctx, library: lib.library, store, errors: runtimeErrors });
  // The error objects of language.md, section 8.3.
  const errorObjects = [
    ...result.meta.errors.map((e) => ({ source: "parser", ...e, path: e.path || undefined })),
    ...runtimeErrors,
  ];
  return {
    tree,
    root: summarize(tree, (ast) => evaluate(ast, ctx), lib.actionParams),
    errors: errorObjects.map(({ code, statementId }) => ({ code, statementId })),
    errorObjects,
    unresolved: result.meta.unresolved,
    orphans: result.meta.orphaned,
    incomplete: result.meta.incomplete,
    state: json(result.stateDeclarations ?? {}),
  };
}

// ─── Canonical form ───

/** Compare strings by Unicode code point (UTF-16 order fixed up for astral characters). */
export function compareCodePoints(a, b) {
  const n = Math.min(a.length, b.length);
  for (let i = 0; i < n; i++) {
    let x = a.charCodeAt(i);
    let y = b.charCodeAt(i);
    if (x === y) continue;
    if (x >= 0xd800 && y >= 0xd800) {
      x = x >= 0xe000 ? x - 0x800 : x + 0x2000;
      y = y >= 0xe000 ? y - 0x800 : y + 0x2000;
    }
    return x - y;
  }
  return a.length - b.length;
}

const cmpNullable = (a, b) => {
  if (a === b) return 0;
  if (a == null) return -1;
  if (b == null) return 1;
  return compareCodePoints(String(a), String(b));
};

const ERROR_FIELDS = ["source", "code", "statementId", "component", "path", "severity"];
const ERROR_ORDER = ["statementId", "code", "source", "component", "path", "severity"];
const compareErrors = (a, b) => {
  for (const k of ERROR_ORDER) {
    const c = cmpNullable(a[k], b[k]);
    if (c) return c;
  }
  return 0;
};

const sortedSet = (xs) => [...new Set(xs ?? [])].sort(compareCodePoints);

/**
 * The summary as a plain JSON value (not yet key-sorted; `stringify` sorts keys).
 *
 * Keys: root, errors, errorObjects, unresolved, orphans, incomplete, state.
 *  - errors:       [{ code, statementId }]                  (Appendix B)
 *  - errorObjects: [{ source, code, statementId, component, path, severity }]
 *                  the structural fields of the section 8.3 error object; message and hint
 *                  are text for the model and never part of the summary.
 */
export function canonicalSummary(ev) {
  const pick = (e, fields) => Object.fromEntries(fields.map((k) => [k, e[k] ?? null]));
  const errorObjects = json(ev.errorObjects)
    .map((e) => pick(e, ERROR_FIELDS))
    .sort(compareErrors);
  return {
    root: json(ev.root) ?? null,
    errors: errorObjects.map((e) => ({ code: e.code, statementId: e.statementId })),
    errorObjects,
    unresolved: sortedSet(ev.unresolved),
    orphans: sortedSet(ev.orphans),
    incomplete: !!ev.incomplete,
    state: json(ev.state) ?? {},
  };
}

/** JSON.stringify of a primitive, with U+2028/U+2029 escaped so line-based readers never split a record. */
const primitive = (v) => {
  const s = JSON.stringify(v) ?? "null";
  return typeof v === "string" ? s.replace(/\u2028/g, "\\u2028").replace(/\u2029/g, "\\u2029") : s;
};

/** JSON text with every object's keys in code point order. Input must already be JSON data. */
export function stringify(v) {
  if (v === null || typeof v !== "object") return primitive(v);
  if (Array.isArray(v)) {
    let s = "[";
    for (let i = 0; i < v.length; i++) s += (i ? "," : "") + stringify(v[i]);
    return s + "]";
  }
  const keys = Object.keys(v).sort(compareCodePoints);
  let s = "{";
  let first = true;
  for (const k of keys) {
    s += (first ? "" : ",") + primitive(k) + ":" + stringify(v[k]);
    first = false;
  }
  return s + "}";
}

/**
 * Summarize a parse result. If lang-core throws while producing or evaluating the result, the
 * summary is `{ "exception": "parse" | "evaluate", "name": <error class name> }` instead.
 */
export function summarizeWith(lib, produce) {
  let result;
  try {
    result = produce();
  } catch (e) {
    return { exception: "parse", name: e?.name ?? "Error" };
  }
  try {
    return canonicalSummary(evaluateResult(result, lib));
  } catch (e) {
    return { exception: "evaluate", name: e?.name ?? "Error" };
  }
}

/** Batch parse of the full text. */
export const summarizeText = (lib, text) => summarizeWith(lib, () => lib.parse(text));

/**
 * Stream the chunks through a fresh streaming parser.
 *  - states[i]: the summary after push(chunks[i]) while the stream is open
 *  - final:     the summary after the host ends the stream (getResult(true))
 *  - batch:     the summary of a batch parse of the joined text
 */
export function summarizeStream(lib, chunks) {
  const parser = lib.streamingParser();
  const states = chunks.map((chunk) => summarizeWith(lib, () => parser.push(chunk, false)));
  const final = summarizeWith(lib, () => parser.getResult(true));
  const batch = summarizeText(lib, chunks.join(""));
  return { states, final, batch };
}
