// Harvests OpenUI Lang programs from a checkout of thesysdev/openui into data/harvested.json,
// so corpus generation never needs the checkout.
//
//   npm run harvest -- <path-to-openui-checkout>
//
// Sources: *.oui files, fenced code blocks in *.md/*.mdx, string values in *.json/*.jsonl/
// *.yaml, and string literals (template literals, triple-quoted strings, plain strings with
// escapes) in source files. A candidate is kept when it holds a statement that calls a
// component and a batch parse with the chosen library yields statements. Each program gets
// the standard library (chat or playground) whose components it uses most.
import "./env.mjs";
import fs from "node:fs";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { chooseStandardLibrary, loadLibrary } from "./library.mjs";
import { LIBRARIES, TOOL_DIR } from "./paths.mjs";
import { compareCodePoints } from "./summary.mjs";

const SRC = path.resolve(process.argv[2] ?? process.env.OPENUI_SRC ?? "");
if (!process.argv[2] && !process.env.OPENUI_SRC) {
  console.error("usage: npm run harvest -- <path-to-openui-checkout>");
  process.exit(2);
}
const OUT = path.join(TOOL_DIR, "data", "harvested.json");

const SKIP_DIRS = new Set(["node_modules", ".git", "dist", "build", ".next", ".turbo", "coverage"]);
const TEXT_EXT = new Set([
  ".oui", ".md", ".mdx", ".json", ".jsonl", ".yaml", ".yml", ".txt",
  ".ts", ".tsx", ".js", ".jsx", ".mjs", ".cjs", ".kt", ".kts", ".swift", ".py", ".vue", ".svelte",
]);

function* walk(dir) {
  for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    if (e.isDirectory()) {
      if (!SKIP_DIRS.has(e.name)) yield* walk(path.join(dir, e.name));
    } else if (TEXT_EXT.has(path.extname(e.name).toLowerCase()) || e.name.endsWith(".tsx.txt")) {
      yield path.join(dir, e.name);
    }
  }
}

// ─── Candidate extraction ───

const STATEMENT_LINE = /^[ \t]*\$?[A-Za-z_]\w*[ \t]*=(?!=)[ \t]*\S/m;

function looksLikeProgram(s) {
  if (s.length < 12 || s.length > 200_000) return false;
  if (!STATEMENT_LINE.test(s)) return false;
  if (!/(^|\n)[ \t]*\$?[A-Za-z_]\w*[ \t]*=[ \t]*[@A-Z\[{"'$0-9-]/.test(s)) return false;
  return /(^|[^@\w.])[A-Z][A-Za-z0-9_]*\(/.test(s);
}

/** Strip the common indentation (Kotlin trimIndent / Swift multi-line strings / dedent). */
function dedent(s) {
  let lines = s.split("\n");
  if (lines.length && lines[0].trim() === "") lines = lines.slice(1);
  if (lines.length && lines[lines.length - 1].trim() === "") lines = lines.slice(0, -1);
  if (lines.length && lines.every((l) => /^\s*\|/.test(l) || l.trim() === "")) {
    return lines.map((l) => l.replace(/^\s*\|/, "")).join("\n"); // trimMargin()
  }
  const indent = Math.min(
    ...lines.filter((l) => l.trim()).map((l) => /^[ \t]*/.exec(l)[0].length),
  );
  return lines.map((l) => l.slice(Number.isFinite(indent) ? indent : 0)).join("\n");
}

const unescapeJs = (body, quote) => {
  try {
    if (quote === '"') return JSON.parse(`"${body}"`);
    return JSON.parse(`"${body.replace(/\\'/g, "'").replace(/"/g, '\\"')}"`);
  } catch {
    return null;
  }
};

function fromSource(text, ext) {
  const out = [];
  // Template literals without interpolation.
  for (const m of text.matchAll(/`((?:[^`\\$]|\\[\s\S]|\$(?!\{))*)`/g)) {
    const body = m[1].replace(/\\([`\\$])/g, "$1").replace(/\\n/g, "\n").replace(/\\t/g, "\t");
    out.push(dedent(body));
  }
  // Triple-quoted strings (Kotlin, Swift, Python).
  for (const m of text.matchAll(/"""([\s\S]*?)"""/g)) {
    let body = m[1];
    if (ext === ".swift" || ext === ".py") body = body.replace(/\\\n/g, "").replace(/\\"/g, '"');
    if (ext === ".kt" || ext === ".kts") body = body.replace(/\$\{'\$'\}/g, "$");
    if (/\$\{|\\\(/.test(body) && ext !== ".py") continue; // interpolated
    out.push(dedent(body));
  }
  // Plain string literals that hold an escaped newline (a program on one source line).
  for (const m of text.matchAll(/"((?:[^"\\\n]|\\.)*\\n(?:[^"\\\n]|\\.)*)"/g)) {
    const s = unescapeJs(m[1], '"');
    if (s && !(ext === ".swift" && /\\\(/.test(m[1])) && !(ext.startsWith(".k") && /\$\{/.test(m[1])))
      out.push(s);
  }
  for (const m of text.matchAll(/'((?:[^'\\\n]|\\.)*\\n(?:[^'\\\n]|\\.)*)'/g)) {
    const s = unescapeJs(m[1], "'");
    if (s) out.push(s);
  }
  // Adjacent string concatenation over lines ("a\n" + "b\n").
  for (const m of text.matchAll(/(?:"(?:[^"\\\n]|\\.)*"\s*\+\s*){2,}"(?:[^"\\\n]|\\.)*"/g)) {
    const parts = [...m[0].matchAll(/"((?:[^"\\\n]|\\.)*)"/g)].map((p) => unescapeJs(p[1], '"'));
    if (parts.every((p) => p !== null)) out.push(parts.join(""));
  }
  return out;
}

function fromMarkdown(text) {
  const out = [];
  for (const m of text.matchAll(/^([ \t]*)(`{3,}|~{3,})[ \t]*([\w.+-]*)[^\n]*\n([\s\S]*?)^\1?[ \t]*\2[ \t]*$/gm)) {
    const tag = m[3].toLowerCase();
    if (["", "openui", "openui-lang", "oui", "text", "txt", "plaintext"].includes(tag)) {
      out.push(dedent(m[4]));
    } else if (["ts", "tsx", "js", "jsx", "typescript", "javascript", "kotlin", "swift", "python", "py"].includes(tag)) {
      out.push(...fromSource(m[4], tag.startsWith("k") ? ".kt" : tag.startsWith("s") ? ".swift" : ".ts"));
    }
  }
  return out;
}

function fromJsonValue(v, out) {
  if (typeof v === "string") {
    out.push(v);
    if (v.includes("```")) out.push(...fromMarkdown(v));
  } else if (Array.isArray(v)) v.forEach((x) => fromJsonValue(x, out));
  else if (v && typeof v === "object") Object.values(v).forEach((x) => fromJsonValue(x, out));
}

function candidates(file, text) {
  const ext = file.endsWith(".tsx.txt") ? ".tsx" : path.extname(file).toLowerCase();
  if (ext === ".oui") return [text];
  if (ext === ".md" || ext === ".mdx") return fromMarkdown(text);
  if (ext === ".json") {
    const out = [];
    try {
      fromJsonValue(JSON.parse(text), out);
    } catch {
      /* not JSON */
    }
    return out;
  }
  if (ext === ".jsonl") {
    const out = [];
    for (const line of text.split("\n")) {
      try {
        fromJsonValue(JSON.parse(line), out);
      } catch {
        /* skip */
      }
    }
    return out;
  }
  if (ext === ".yaml" || ext === ".yml" || ext === ".txt") {
    const out = [];
    for (const m of text.matchAll(/^([ \t]*)[\w-]+:[ \t]*[|>][-+]?[ \t]*\n((?:\1[ \t]+[^\n]*\n|[ \t]*\n)+)/gm))
      out.push(dedent(m[2]));
    if (ext === ".txt") out.push(text, ...fromSource(text, ".ts"));
    return out;
  }
  return fromSource(text, ext);
}

// ─── Validation ───

const normalize = (s) => s.replace(/\r\n/g, "\n").replace(/^\s*\n/, "").trimEnd() + "\n";

function gitHead(dir) {
  try {
    return execFileSync("git", ["-C", dir, "rev-parse", "HEAD"], { encoding: "utf8" }).trim();
  } catch {
    return null;
  }
}

const seen = new Map();
let files = 0;
let raw = 0;
for (const file of walk(SRC)) {
  const rel = path.relative(SRC, file).split(path.sep).join("/");
  if (rel.startsWith("spec/fixtures/")) continue; // the fixtures are a corpus source of their own
  const text = fs.readFileSync(file, "utf8");
  if (!/=/.test(text)) continue;
  files++;
  for (const c of candidates(file, text)) {
    if (!looksLikeProgram(c)) continue;
    raw++;
    const program = normalize(c);
    if (seen.has(program)) {
      seen.get(program).sources.push(rel);
      continue;
    }
    const choice = chooseStandardLibrary(program);
    const lib = loadLibrary(choice.id);
    let ok = false;
    try {
      const r = lib.parse(program);
      ok = r.meta.statementCount > 0 && (r.root !== null || !!r.rootExpression || choice.coverage > 0);
    } catch {
      ok = false;
    }
    if (!ok) continue;
    seen.set(program, {
      library: choice.id,
      coverage: Math.round(choice.coverage * 1000) / 1000,
      sources: [rel],
      text: program,
    });
  }
}

const programs = [...seen.values()]
  .map((p) => ({ ...p, sources: [...new Set(p.sources)].sort(compareCodePoints) }))
  .sort((a, b) => compareCodePoints(a.sources[0], b.sources[0]) || compareCodePoints(a.text, b.text));
// Stable ids: first source path plus a counter per path.
const perSource = new Map();
for (const p of programs) {
  const n = (perSource.get(p.sources[0]) ?? 0) + 1;
  perSource.set(p.sources[0], n);
  p.id = `${p.sources[0]}#${n}`;
}

fs.mkdirSync(path.dirname(OUT), { recursive: true });
fs.writeFileSync(
  OUT,
  JSON.stringify(
    {
      source: "thesysdev/openui",
      commit: gitHead(SRC),
      programs: programs.map(({ id, library, coverage, sources, text }) => ({ id, library, coverage, sources, text })),
    },
    null,
    1,
  ) + "\n",
);
const by = (k) => programs.filter((p) => p.library === LIBRARIES[k]).length;
console.log(
  `harvest: ${files} files scanned, ${raw} candidates, ${programs.length} unique programs ` +
    `(chat ${by("chat")}, playground ${by("playground")}, ` +
    `${programs.filter((p) => p.coverage >= 0.5).length} with >=50% library coverage) -> ${path.relative(TOOL_DIR, OUT)}`,
);
