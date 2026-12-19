// Shared helpers: the oracle (lang-core 1.3.1 under tools/reference), system prompts, paths.
import "../../reference/src/env.mjs";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { loadLibrary } from "../../reference/src/library.mjs";
import { LIBRARIES, REPO_DIR, repoPath } from "../../reference/src/paths.mjs";
import { stringify, summarizeStream } from "../../reference/src/summary.mjs";

export const TOOL_DIR = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
export const OUT_DIR = path.join(TOOL_DIR, "out");
export const CAPTURE_DIR = path.join(OUT_DIR, "captures");
export { LIBRARIES, REPO_DIR, loadLibrary, repoPath, stringify, summarizeStream };

// The same lang-core instance the oracle uses (tools/reference/node_modules).
const langCore = await import(
  pathToFileURL(path.join(REPO_DIR, "tools", "reference", "node_modules", "@openuidev", "lang-core", "dist", "index.mjs")).href
);

export const readJson = (file) => JSON.parse(fs.readFileSync(file, "utf8"));
export const sha256 = (text) => crypto.createHash("sha256").update(text, "utf8").digest("hex");

// Names the official prompt options mention that the vendored LibrarySpecs do not define (the
// specs are a snapshot of the standard libraries from before the card blocks were added).
// Action steps (@ToAssistant, @OpenUrl, ...) are not components and stay.
const STEP_NAMES = new Set(["ToAssistant", "OpenUrl", "Set", "Reset", "Run", "Action"]);

function usesOnly(text, spec) {
  const have = new Set(Object.keys(spec.components));
  for (const m of text.matchAll(/\b([A-Z][A-Za-z0-9]*)\b/g)) {
    const name = m[1];
    if (have.has(name) || STEP_NAMES.has(name)) continue;
    if (KNOWN_ABSENT.has(name) || [...KNOWN_ABSENT].some((n) => name.startsWith(n))) return false;
  }
  return true;
}

const KNOWN_ABSENT = new Set([
  "SnippetCard", "OverviewCard", "ContextCard", "CompositeCard", "VisualCard", "InlineHeader", "IconText",
  "Icon", "BoldText", "Text", "ImageText", "MetricIndicator", "EntityList", "EditableTable", "OptionCard",
  "Chips", "ChipItem",
]);

/**
 * The system prompt for a standard library: lang-core's generateSystemPrompt with the official
 * prompt options of that library (examples and additional rules from @openuidev/react-ui), minus
 * the examples and rules that use components the vendored spec does not have.
 */
export function systemPrompt(library) {
  const spec = readJson(repoPath(LIBRARIES[library]));
  const official = readJson(path.join(TOOL_DIR, "data", "prompt-options.json"))[library];
  const promptOptions = {
    examples: official.examples.filter((e) => usesOnly(e, spec)),
    additionalRules: official.additionalRules.filter((r) => usesOnly(r, spec)),
  };
  const prompt = langCore.generateSystemPrompt({ library: spec, promptOptions });
  return { prompt, hash: sha256(prompt), promptOptions };
}

/** Oracle check of one program: final summary after the stream ends, and the error codes. */
export function check(library, chunks) {
  const lib = loadLibrary(LIBRARIES[library]);
  const { states, final } = summarizeStream(lib, chunks);
  const errors = final.exception ? [{ code: `exception:${final.exception}` }] : final.errors ?? [];
  return { states: states.length, final, errors, rootRendered: !!final.root, rootType: final.root?.type ?? null };
}
