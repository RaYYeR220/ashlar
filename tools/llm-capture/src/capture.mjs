// Streams chat completions from an OpenAI-compatible endpoint and records every SSE delta exactly
// as it arrived, with its arrival time.
//
//   node src/capture.mjs --model=<id> [--ids=a,b] [--library=chat|playground] [--limit=N]
//                        [--prompts=prompts.json] [--budget=2] [--max-calls=150] [--concurrency=4]
//                        [--max-tokens=1500] [--temperature=0.7] [--redo] [--dry-run]
//
// Key: LLM_API_KEY or VENICE_API_KEY, or --key-file=<file> holding a VENICE_API_KEY= line.
// Base URL: LLM_BASE_URL (default https://api.venice.ai/api/v1).
//
// One capture per call goes to out/captures/<promptId>__<model>.json; out/index.jsonl gets one
// line per capture and out/ledger.jsonl one line per paid call (spend and call caps are checked
// against the whole ledger, across runs). A follow-up prompt ({"after": "<id>"}) is sent with the
// earlier exchange as history, so it runs after that capture exists for the same model.
import fs from "node:fs";
import path from "node:path";
import { CAPTURE_DIR, OUT_DIR, TOOL_DIR, readJson, systemPrompt } from "./lib.mjs";

const args = Object.fromEntries(
  process.argv.slice(2).map((a) => {
    const [k, ...v] = a.replace(/^--/, "").split("=");
    return [k, v.length ? v.join("=") : true];
  }),
);
const MODEL = args.model ?? fail("--model is required");
const BASE_URL = (process.env.LLM_BASE_URL ?? "https://api.venice.ai/api/v1").replace(/\/$/, "");
const BUDGET = Number(args.budget ?? 2);
const MAX_CALLS = Number(args["max-calls"] ?? 150);
const CONCURRENCY = Number(args.concurrency ?? 4);
const MAX_TOKENS = Math.min(Number(args["max-tokens"] ?? 1500), 1500);
const TEMPERATURE = Number(args.temperature ?? 0.7);
const IDLE_TIMEOUT_MS = 90_000;

function fail(message) {
  console.error(message);
  process.exit(2);
}

function apiKey() {
  const fromEnv = process.env.LLM_API_KEY || process.env.VENICE_API_KEY;
  if (fromEnv) return fromEnv.trim();
  if (args["key-file"]) {
    const line = fs
      .readFileSync(String(args["key-file"]), "utf8")
      .split(/\r?\n/)
      .find((l) => /^\s*(export\s+)?VENICE_API_KEY\s*=/.test(l));
    if (line) return line.slice(line.indexOf("=") + 1).trim().replace(/^["']|["']$/g, "");
  }
  return fail("no API key: set LLM_API_KEY / VENICE_API_KEY or pass --key-file");
}

const modelSlug = (m) => m.replace(/[^\w.-]+/g, "_");
const captureFile = (promptId, model) => path.join(CAPTURE_DIR, `${promptId}__${modelSlug(model)}.json`);
const readLines = (file) =>
  fs.existsSync(file) ? fs.readFileSync(file, "utf8").split("\n").filter(Boolean).map((l) => JSON.parse(l)) : [];
const append = (file, obj) => fs.appendFileSync(file, JSON.stringify(obj) + "\n");

// ─── Pricing (USD per million tokens), from the endpoint's model list ───

async function pricing(key) {
  const cache = path.join(OUT_DIR, "models.json");
  let list;
  if (fs.existsSync(cache) && Date.now() - fs.statSync(cache).mtimeMs < 6 * 3600_000) list = readJson(cache);
  else {
    const res = await fetch(`${BASE_URL}/models?type=text`, { headers: { Authorization: `Bearer ${key}` } });
    if (!res.ok) fail(`GET /models: HTTP ${res.status}`);
    list = await res.json();
    fs.writeFileSync(cache, JSON.stringify(list));
  }
  const entry = list.data.find((m) => m.id === MODEL) ?? fail(`model ${MODEL} is not listed`);
  const spec = entry.model_spec ?? {};
  const p = spec.pricing ?? {};
  return {
    input: p.input?.usd ?? fail(`no input price for ${MODEL}`),
    cachedInput: p.cache_input?.usd ?? p.input.usd,
    output: p.output?.usd ?? fail(`no output price for ${MODEL}`),
    reasoningEffort: spec.capabilities?.supportsReasoningEffort
      ? (spec.capabilities.reasoningEffortOptions ?? []).includes("none") ? "none" : spec.capabilities.reasoningEffortOptions?.[0]
      : null,
    supportsReasoning: !!spec.capabilities?.supportsReasoning,
  };
}

const costOf = (usage, price) => {
  if (!usage) return null;
  const cached = usage.prompt_tokens_details?.cached_tokens ?? 0;
  const fresh = Math.max(0, (usage.prompt_tokens ?? 0) - cached);
  return (fresh * price.input + cached * price.cachedInput + (usage.completion_tokens ?? 0) * price.output) / 1e6;
};

// ─── One streamed call ───

async function stream(key, price, messages) {
  const body = {
    model: MODEL,
    messages,
    stream: true,
    stream_options: { include_usage: true },
    max_tokens: MAX_TOKENS,
    temperature: TEMPERATURE,
    venice_parameters: { include_venice_system_prompt: false, disable_thinking: true },
  };
  if (price.reasoningEffort) body.reasoning_effort = price.reasoningEffort;

  const controller = new AbortController();
  let idle = setTimeout(() => controller.abort(), IDLE_TIMEOUT_MS);
  const t0 = performance.now();
  const ms = () => Math.round((performance.now() - t0) * 10) / 10;
  const out = { chunks: [], deltaTimesMs: [], reasoningChunks: 0, sseEvents: 0, finishReason: null, usage: null };
  let res;
  try {
    res = await fetch(`${BASE_URL}/chat/completions`, {
      method: "POST",
      headers: { Authorization: `Bearer ${key}`, "Content-Type": "application/json", Accept: "text/event-stream" },
      body: JSON.stringify(body),
      signal: controller.signal,
    });
  } catch (e) {
    clearTimeout(idle);
    return { ...out, error: `request: ${e.name}`, paid: false, totalMs: ms() };
  }
  out.status = res.status;
  if (!res.ok) {
    clearTimeout(idle);
    const text = await res.text().catch(() => "");
    return { ...out, error: `HTTP ${res.status}: ${text.slice(0, 300)}`, paid: false, totalMs: ms() };
  }
  const decoder = new TextDecoder();
  let buffer = "";
  const handleEvent = (raw) => {
    const data = raw
      .split(/\r?\n/)
      .filter((l) => l.startsWith("data:"))
      .map((l) => l.slice(5).replace(/^ /, ""))
      .join("\n");
    if (!data) return;
    out.sseEvents++;
    if (data === "[DONE]") return;
    const msg = JSON.parse(data);
    out.responseId ??= msg.id;
    out.responseModel ??= msg.model;
    if (msg.usage) out.usage = msg.usage;
    if (msg.error) out.error = `stream error: ${JSON.stringify(msg.error).slice(0, 300)}`;
    const choice = msg.choices?.[0];
    if (!choice) return;
    const delta = choice.delta ?? {};
    if (typeof delta.reasoning_content === "string" && delta.reasoning_content) out.reasoningChunks++;
    if (typeof delta.content === "string" && delta.content !== "") {
      out.chunks.push(delta.content);
      out.deltaTimesMs.push(ms());
    }
    if (choice.finish_reason) out.finishReason = choice.finish_reason;
  };
  try {
    for await (const piece of res.body) {
      clearTimeout(idle);
      idle = setTimeout(() => controller.abort(), IDLE_TIMEOUT_MS);
      buffer += decoder.decode(piece, { stream: true });
      let cut;
      while ((cut = buffer.search(/\r?\n\r?\n/)) >= 0) {
        const raw = buffer.slice(0, cut);
        buffer = buffer.slice(cut).replace(/^\r?\n\r?\n/, "");
        handleEvent(raw);
      }
    }
    buffer += decoder.decode();
    if (buffer.trim()) handleEvent(buffer);
  } catch (e) {
    out.error = `stream: ${e.name}`;
  } finally {
    clearTimeout(idle);
  }
  out.totalMs = ms();
  out.paid = true;
  return out;
}

// ─── Run ───

const key = apiKey();
fs.mkdirSync(CAPTURE_DIR, { recursive: true });
const price = await pricing(key);
const prompts = readJson(path.join(TOOL_DIR, String(args.prompts ?? "prompts.json")));
const byId = new Map(prompts.map((p) => [p.id, p]));
const ledgerFile = path.join(OUT_DIR, "ledger.jsonl");
const indexFile = path.join(OUT_DIR, "index.jsonl");
const ledger = readLines(ledgerFile);
let spent = ledger.reduce((s, l) => s + (l.costUsd ?? 0), 0);
let calls = ledger.length;
const sys = { chat: systemPrompt("chat"), playground: systemPrompt("playground") };
for (const [lib, s] of Object.entries(sys)) {
  const file = path.join(TOOL_DIR, "system-prompts", `${lib}-${s.hash.slice(0, 12)}.txt`);
  if (!fs.existsSync(file)) {
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, s.prompt);
  }
}

let todo = prompts;
if (args.ids) {
  const ids = new Set(String(args.ids).split(","));
  todo = todo.filter((p) => ids.has(p.id));
}
if (args.library) todo = todo.filter((p) => p.library === args.library);
if (!args.redo) todo = todo.filter((p) => !fs.existsSync(captureFile(p.id, MODEL)));
if (args.limit) todo = todo.slice(0, Number(args.limit));

// Worst case for one call: the whole prompt uncached (about 3.5 characters a token) plus max_tokens out.
const worstCase = (p) => {
  const chars = sys[p.library].prompt.length + p.user.length + (p.after ? 6000 : 0);
  return ((chars / 3.5) * price.input + MAX_TOKENS * price.output) / 1e6;
};
const estimate = todo.reduce((s, p) => s + worstCase(p), 0);
console.log(
  `${MODEL}: ${todo.length} calls, worst case $${estimate.toFixed(3)} ` +
    `(in $${price.input}/M, out $${price.output}/M); ledger so far ${calls} calls, $${spent.toFixed(4)}; ` +
    `caps $${BUDGET}, ${MAX_CALLS} calls`,
);
if (args["dry-run"]) todo = [];

let stopped = null;
async function runOne(p) {
  if (stopped) return;
  if (calls >= MAX_CALLS) return void (stopped = `call cap ${MAX_CALLS}`);
  if (spent + worstCase(p) > BUDGET) return void (stopped = `budget $${BUDGET}`);
  const messages = [{ role: "system", content: sys[p.library].prompt }];
  const history = [];
  if (p.after) {
    const base = byId.get(p.after) ?? fail(`${p.id}: unknown base ${p.after}`);
    const baseFile = captureFile(base.id, MODEL);
    if (!fs.existsSync(baseFile)) return console.log(`skip ${p.id}: no capture of ${base.id} yet`);
    const prev = readJson(baseFile);
    history.push({ role: "user", content: prev.user }, { role: "assistant", content: prev.chunks.join("") });
  }
  messages.push(...history, { role: "user", content: p.user });
  calls++;
  const r = await stream(key, price, messages);
  const costUsd = r.paid ? costOf(r.usage, price) ?? worstCase(p) : 0;
  spent += costUsd;
  append(ledgerFile, { at: new Date().toISOString(), prompt: p.id, model: MODEL, paid: r.paid, costUsd, usage: r.usage, error: r.error ?? null });
  if (!r.paid || r.chunks.length === 0) {
    console.log(`FAIL ${p.id}: ${r.error ?? "no content"}`);
    return;
  }
  const record = {
    id: `${p.id}__${modelSlug(MODEL)}`,
    promptId: p.id,
    model: MODEL,
    responseModel: r.responseModel ?? null,
    responseId: r.responseId ?? null,
    library: p.library,
    kind: p.kind,
    game: !!p.game,
    systemPromptHash: sys[p.library].hash,
    user: p.user,
    history,
    params: { max_tokens: MAX_TOKENS, temperature: TEMPERATURE, reasoning_effort: price.reasoningEffort ?? null },
    capturedAt: new Date().toISOString(),
    chunks: r.chunks,
    deltaTimesMs: r.deltaTimesMs,
    ttftMs: r.deltaTimesMs[0] ?? null,
    totalMs: r.totalMs,
    sseEvents: r.sseEvents,
    reasoningChunks: r.reasoningChunks,
    finishReason: r.finishReason,
    usage: r.usage,
    costUsd,
    error: r.error ?? null,
  };
  fs.writeFileSync(captureFile(p.id, MODEL), JSON.stringify(record, null, 1) + "\n");
  append(indexFile, {
    id: record.id, file: path.relative(TOOL_DIR, captureFile(p.id, MODEL)).split(path.sep).join("/"),
    promptId: p.id, model: MODEL, library: p.library, kind: p.kind, game: record.game,
    chunks: r.chunks.length, chars: r.chunks.join("").length, ttftMs: record.ttftMs, totalMs: r.totalMs,
    finishReason: r.finishReason, usage: r.usage, costUsd, error: record.error,
  });
  const tps = r.usage?.completion_tokens && r.deltaTimesMs.length > 1
    ? r.usage.completion_tokens / ((r.totalMs - r.deltaTimesMs[0]) / 1000) : null;
  console.log(
    `ok ${p.id}: ${r.chunks.length} deltas, ${r.usage?.completion_tokens ?? "?"} tok, ttft ${record.ttftMs}ms, ` +
      `${tps ? tps.toFixed(0) : "?"} tok/s, ${r.finishReason}, $${costUsd.toFixed(5)} (total $${spent.toFixed(4)})`,
  );
}

async function pool(list) {
  let i = 0;
  await Promise.all(
    Array.from({ length: Math.min(CONCURRENCY, list.length) }, async () => {
      while (i < list.length && !stopped) await runOne(list[i++]);
    }),
  );
}

// Base prompts first, then follow-ups (their history is the base capture).
await pool(todo.filter((p) => !p.after));
await pool(todo.filter((p) => p.after));
console.log(`done: ledger ${calls} calls, $${spent.toFixed(4)}${stopped ? `; stopped at ${stopped}` : ""}`);
