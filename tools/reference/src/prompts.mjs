// Generates the prompt corpus: system prompts, cloud config blocks and authored LibrarySpecs,
// written by the official lang-core, for the C++ port to reproduce byte for byte.
//
//   npm run prompts          -> out/prompts.jsonl
//
// Records (one JSON object per line):
//   {"id", "library", "options", "prompt"}              generateSystemPrompt({library, promptOptions: options})
//   {"id", "library", "cloud": {...}, "prompt"|"error"}  generateSystemPrompt({cloud: true, ...})
//   {"id", "authored", "spec"}                           JSON.stringify(lib.toSpec(), null, 2) of a library
//                                                        built in code from data/prompt-libraries.json
//   {"id", "failure", "error"}                           a definition createLibrary()/extend() rejects
//
// "library" is a repo-relative LibrarySpec path, "authored:<name>" for a library built in code, or
// "inline:<name>" for one of the INLINE specs below (cloud records carry those under "libraryJson").
import "./env.mjs";
import fs from "node:fs";
import path from "node:path";
import * as z from "zod/v4";
import {
  action,
  createLibrary,
  defineAction,
  defineComponent,
  defineFunction,
  generateSystemPrompt,
  markReactive,
  steps,
  tagSchemaId,
} from "@openuidev/lang-core";
import { LIBRARIES, TOOL_DIR, repoPath } from "./paths.mjs";

// ─── Libraries built in code ────────────────────────────────────────────────

const DSL = JSON.parse(fs.readFileSync(path.join(TOOL_DIR, "data", "prompt-libraries.json"), "utf8"));

// A definition's components are built lazily (shape getters, memoized) so a component can refer
// to itself or to one defined after it, as the zod docs recommend for recursive types.
function makeScope(def, parent) {
  const scope = { components: new Map(), actions: new Map(), types: new Map(), parent };
  const typeCache = new Map();
  scope.type = (name) => {
    if (!(name in (def.types ?? {}))) return parent ? parent.type(name) : fail(`unknown type ${name}`);
    if (!typeCache.has(name)) typeCache.set(name, build(def.types[name], scope));
    return typeCache.get(name);
  };
  scope.component = (name) => scope.components.get(name) ?? parent?.component(name) ?? fail(`unknown component ${name}`);
  scope.action = (name) => scope.actions.get(name) ?? parent?.action(name) ?? fail(`unknown action ${name}`);
  return scope;
}

function fail(message) {
  throw new Error(message);
}

function lazyShape(props, scope) {
  const shape = {};
  for (const [key, node] of Object.entries(props ?? {})) {
    let built;
    Object.defineProperty(shape, key, {
      enumerable: true,
      configurable: true,
      get() {
        built ??= build(node, scope);
        return built;
      },
    });
  }
  return shape;
}

function build(node, scope) {
  switch (node.t) {
    case "string": return z.string();
    case "number": return z.number();
    case "boolean": return z.boolean();
    case "any": return z.any();
    case "enum": return z.enum(node.values);
    case "literal": return z.literal(node.value);
    case "array": return z.array(build(node.of, scope));
    case "object": return z.object(Object.fromEntries(Object.entries(node.shape).map(([k, v]) => [k, build(v, scope)])));
    case "union": return z.union(node.of.map((o) => build(o, scope)));
    case "record": return z.record(build(node.key, scope), build(node.value, scope));
    case "optional": return build(node.of, scope).optional();
    case "nullable": return build(node.of, scope).nullable();
    case "default": return build(node.of, scope).default(node.value);
    case "reactive": { const s = build(node.of, scope); markReactive(s); return s; }
    case "named": { const s = build(node.of, scope); tagSchemaId(s, node.name); return s; }
    case "type": return scope.type(node.name);
    case "ref": return scope.component(node.component).ref;
    case "action": return action();
    case "actionRef": return steps[node.name]?.ref ?? scope.action(node.name).ref;
    default: return fail(`unknown schema node ${node.t}`);
  }
}

function defineComponents(list, scope) {
  return list.map((c) => {
    const comp = defineComponent({ name: c.name, description: c.description, props: z.object(lazyShape(c.props, scope)), component: null });
    scope.components.set(c.name, comp);
    return comp;
  });
}

const defineActions = (list, scope) =>
  (list ?? []).map((a) => {
    const act = defineAction({ name: a.name, description: a.description, params: z.object(lazyShape(a.params, scope)) });
    scope.actions.set(a.name, act);
    return act;
  });

const defineFunctions = (list, scope) =>
  (list ?? []).map((f) =>
    defineFunction({
      name: f.name,
      description: f.description,
      params: z.object(lazyShape(f.params, scope)),
      ...(f.returns ? { returns: build(f.returns, scope) } : {}),
      fn: () => null,
    }),
  );

function buildOne(def, built) {
    if (def.base) {
      const base = built.get(def.base) ?? fail(`unknown base ${def.base}`);
      const scope = makeScope(def.extend, base.scope);
      const ext = def.extend;
      // extension components are defined first, so refs inside the extension see them by name
      const addEntries = (ext.components?.add ?? []).map((e) => ("component" in e ? { def: e.component, slots: e.slots } : { def: e }));
      const added = defineComponents(addEntries.map((e) => e.def), scope);
      const overrides = defineComponents(ext.components?.override ?? [], scope);
      const actions = defineActions(ext.actions?.add, scope);
      const functions = defineFunctions(ext.functions?.add, scope);
      const lib = base.lib.extend({
        components: {
          add: added.map((comp, i) => (addEntries[i].slots ? { component: comp, slots: addEntries[i].slots } : comp)),
          override: overrides,
          remove: ext.components?.remove ?? [],
        },
        functions: { add: functions },
        actions: { add: actions },
      });
      return { def, lib, scope, tools: def.tools ?? base.tools };
    }
    const scope = makeScope(def);
    const components = defineComponents(def.components, scope);
    const actions = defineActions(def.actions, scope);
    const functions = defineFunctions(def.functions, scope);
    const lib = createLibrary({
      components,
      ...(def.componentGroups ? { componentGroups: def.componentGroups } : {}),
      ...(functions.length ? { functions } : {}),
      ...(actions.length ? { actions } : {}),
      ...(def.root ? { root: def.root } : {}),
      ...(def.id ? { id: def.id } : {}),
    });
    return { def, lib, scope, tools: def.tools };
}

function buildAuthored() {
  const built = new Map();
  for (const def of DSL.libraries) built.set(def.name, buildOne(def, built));
  return built;
}

// ─── Prompt options ─────────────────────────────────────────────────────────

const TOOL_SPECS = [
  {
    name: "list_tickets",
    description: "List support tickets.",
    inputSchema: {
      type: "object",
      properties: {
        status: { type: "string", enum: ["open", "closed"] },
        limit: { type: "integer" },
        tags: { type: "array", items: { type: "string" } },
        filter: { type: "object", properties: { since: { type: "string" }, mine: { type: "boolean" } }, required: ["since"] },
        any: {},
        list: { type: "array" },
        blob: { type: "object" },
        either: { type: ["string", "null"] },
        priority: { type: "number", enum: [1, 2, 3] },
      },
      required: ["status"],
    },
    outputSchema: {
      type: "object",
      properties: {
        rows: { type: "array", items: { type: "object", properties: { id: { type: "number" }, title: { type: "string" } } } },
        total: { type: "integer" },
        ok: { type: "boolean" },
        meta: { type: "object" },
        extra: {},
        "10": { type: "string" },
        "2": { type: "number" },
      },
    },
    annotations: { readOnlyHint: true },
  },
  { name: "create_ticket", inputSchema: { type: "object", properties: { title: { type: "string" } }, required: ["title"] }, outputSchema: { type: "string" } },
  { name: "ping", description: "Health check.", inputSchema: { type: "object" }, outputSchema: { type: "boolean" }, annotations: { readOnlyHint: true, destructiveHint: false } },
  { name: "stats", description: "Numbers.", inputSchema: {}, outputSchema: { type: "array" } },
  { name: "count", description: "", inputSchema: { type: "object", properties: {} }, outputSchema: { type: "number" } },
  { name: "nothing", description: "Returns nothing useful.", inputSchema: { type: "object", properties: { x: { type: "number" } } }, outputSchema: {} },
  { name: "fire_and_forget", description: "No output schema.", inputSchema: { type: "object", properties: { id: { type: "string" } } } },
];

const UNICODE = "Ünïcødé — 日本語 🚀 \u2028 tab\tend";

const OPTION_SETS = [
  ["default", {}],
  ["toolCalls", { toolCalls: true }],
  ["toolCalls-off", { toolCalls: false }],
  ["bindings", { bindings: true }],
  ["bindings-off", { bindings: false }],
  ["builtinFunctions", { builtinFunctions: true }],
  ["builtinFunctions-off", { builtinFunctions: false }],
  ["editMode", { editMode: true }],
  ["inlineMode", { inlineMode: true }],
  ["editMode-off+inlineMode-off", { editMode: false, inlineMode: false }],
  ["tools-names", { tools: ["list_tickets", "create_ticket"] }],
  ["tools-specs", { tools: TOOL_SPECS }],
  ["tools-mixed", { tools: [TOOL_SPECS[0], "refresh_cache", TOOL_SPECS[6], "audit_log"] }],
  ["tools-empty", { tools: [] }],
  ["tools+toolCalls-off", { tools: ["list_tickets"], toolCalls: false }],
  ["tools+bindings-off", { tools: TOOL_SPECS.slice(0, 2), bindings: false }],
  ["toolCalls+bindings-off", { toolCalls: true, bindings: false }],
  ["toolCalls-off+bindings", { toolCalls: false, bindings: true }],
  ["toolCalls+builtinFunctions-off", { toolCalls: true, builtinFunctions: false }],
  ["bindings+builtinFunctions-off", { bindings: true, builtinFunctions: false }],
  ["preamble", { preamble: "You build dashboards for a game studio. Respond with openui-lang only." }],
  ["preamble-empty", { preamble: "" }],
  ["examples", { examples: ["root = Stack([title])\ntitle = Text(\"Hello\")", "root = Card([])"] }],
  ["toolExamples", { toolExamples: ["data = Query(\"list_tickets\", {}, {rows: []})\nroot = Stack([@Each(data.rows, \"t\", Text(t.title))])"] }],
  ["examples+toolExamples", { examples: ["root = Stack([])"], toolExamples: ["root = Stack([])\ndata = Query(\"ping\", {}, {})"] }],
  ["examples-empty", { examples: [], toolExamples: [] }],
  ["additionalRules", { additionalRules: ["Never use more than three charts.", "Prefer tables for comparisons."] }],
  ["additionalRules-empty", { additionalRules: [] }],
  ["editMode+inlineMode", { editMode: true, inlineMode: true }],
  ["unicode", { preamble: UNICODE, additionalRules: [UNICODE, ""], examples: [UNICODE] }],
  [
    "everything",
    {
      tools: TOOL_SPECS,
      editMode: true,
      inlineMode: true,
      preamble: "You are the level designer's assistant.",
      examples: ["root = Stack([])"],
      toolExamples: ["data = Query(\"list_tickets\", {}, {rows: []})"],
      additionalRules: ["Keep it short."],
    },
  ],
  ["everything-off", { toolCalls: false, bindings: false, builtinFunctions: false, editMode: false, inlineMode: false, tools: [] }],
];

// The official prompt options of the standard libraries, as @openuidev/react-ui exports them
// (spec/libraries/prompt-options.json): the chat templates call
// generateSystemPrompt({ library, promptOptions }) with these, alone or with what the host adds.
const OFFICIAL_OPTIONS = JSON.parse(fs.readFileSync(repoPath("spec/libraries/prompt-options.json"), "utf8"));
const OFFICIAL = { chat: OFFICIAL_OPTIONS.openuiChatPromptOptions, playground: OFFICIAL_OPTIONS.openuiPromptOptions };

// @openuidev/assistant-ui's createOpenUIInstructions(): the library's options, its own preamble,
// two more rules after the official ones.
const assistantUi = (options) => ({
  ...options,
  preamble: [
    "Render requested interfaces by calling present_openui or prompt_openui.",
    "Use present_openui for complete responses that may include optional follow-up suggestions, and prompt_openui when the current response requires the user to submit a choice or form.",
    "Set the ui argument to valid OpenUI Lang without markdown fences.",
    "Make the tool call the entire response and never return OpenUI Lang as assistant text.",
  ].join(" "),
  additionalRules: [
    ...(options.additionalRules ?? []),
    "When using present_openui, FollowUpBlock clicks start a new user turn automatically, and ListBlock items may use @ToAssistant for optional drill-down actions. Do not use present_openui for a required form or choice submission.",
    "When using prompt_openui, include exactly one terminal @ToAssistant action that submits the form or choice.",
  ],
});

function officialSets(short) {
  const own = OFFICIAL[short];
  const other = OFFICIAL[short === "chat" ? "playground" : "chat"];
  return [
    ["official", own],
    ["official-examples", { examples: own.examples }],
    ["official-rules", { additionalRules: own.additionalRules }],
    ["official+tools", { ...own, tools: TOOL_SPECS }],
    ["official+tools-names+editMode", { ...own, tools: ["list_tickets", "create_ticket"], editMode: true, inlineMode: true }],
    ["official+bindings+builtinFunctions-off", { ...own, bindings: true, builtinFunctions: false }],
    ["official+preamble", { ...own, preamble: "You build dashboards for a game studio." }],
    ["official+assistant-ui", assistantUi(own)],
    [`official-${short === "chat" ? "playground" : "chat"}-options`, other],
  ];
}

const OFFICIAL_CLOUD_SETS = (short) => [
  ["official", { promptOptions: OFFICIAL[short] }],
  ["official+instructions", { promptOptions: OFFICIAL[short], instructions: "Answer in French." }],
  ["official+stripped-options", { promptOptions: { ...OFFICIAL[short], tools: ["list_tickets"], editMode: true } }],
];

// ─── Cloud mode ─────────────────────────────────────────────────────────────

const CLOUD_SETS = [
  ["plain", {}],
  ["instructions", { instructions: "Answer in French.\nKeep answers short." }],
  ["examples", { promptOptions: { examples: ["root = Stack([])"] } }],
  ["all-options", { promptOptions: { examples: ["root = Stack([])"], preamble: "Be brief.", additionalRules: ["One chart at most."] }, instructions: "Extra." }],
  ["stripped-options", { promptOptions: { tools: ["list_tickets"], editMode: true, toolCalls: true } }],
  ["empty-strings", { promptOptions: { preamble: "", examples: [], additionalRules: [] }, instructions: "" }],
  ["unicode", { promptOptions: { preamble: UNICODE }, instructions: UNICODE }],
];

// Cloud validation cases: specs written inline (the library must pass validateChatLibrary).
const INLINE = {
  "not-object": "just a string",
  "array": [],
  "no-schema": { root: "A", components: {} },
  "empty-defs": { schema: { $defs: {} } },
  "root-empty": { root: "", schema: { $defs: { A: { type: "object" } } } },
  "root-missing": { root: "Missing", schema: { $defs: { A: { type: "object" }, B: { type: "object" } } } },
  "bad-def": { schema: { $defs: { A: 3, B: { properties: [] } } } },
  "bad-required": { schema: { $defs: { A: { properties: { x: {} }, required: "x" }, B: { properties: { x: {} }, required: ["x", "y", 4] }, C: { required: ["z"] } } } },
  "bad-refs": { schema: { $defs: { A: { properties: { a: { $ref: "#/$defs/B" }, b: { items: [{ $ref: "#/definitions/A" }, { anyOf: [{ $ref: "#/$defs/" }, { $ref: "#/$defs/A" }] }] }, c: { $ref: 5 } } } } } },
  "bad-groups": { schema: { $defs: { A: { type: "object" } } }, componentGroups: [{ name: "G", components: ["A", "Nope", 7] }, { name: 5 }, "x"] },
  "spec-prompt-options": {
    root: "A",
    components: { A: { signature: "A()", description: "An A." } },
    schema: { $defs: { A: { type: "object", properties: {} } } },
    promptOptions: { examples: ["root = A()"], tools: ["dropped"] },
    version: "1.0.0",
    "2": "integer-like key",
  },
};

const INLINE_CLOUD_SETS = {
  "spec-prompt-options": [
    ["from-spec", {}],
    ["same-at-root", { promptOptions: { examples: ["root = A()"] } }],
    ["different-at-root", { promptOptions: { examples: ["root = B()"] } }],
    ["root-adds-preamble", { promptOptions: { examples: ["root = A()"], preamble: "Hi." } }],
  ],
};

// ─── Write ──────────────────────────────────────────────────────────────────

function cloudRecord(id, library, libraryJson, set) {
  const input = { cloud: true, ...(libraryJson !== undefined ? { library: libraryJson } : {}), ...set };
  const record = { id, library, cloud: set };
  if (library?.startsWith("inline:")) record.libraryJson = libraryJson;
  try {
    record.prompt = generateSystemPrompt(input);
  } catch (err) {
    record.error = err.message;
  }
  return record;
}

function main() {
  const records = [];
  const specs = [
    ["fixtures", LIBRARIES.fixtures],
    ["chat", LIBRARIES.chat],
    ["playground", LIBRARIES.playground],
  ].map(([short, rel]) => ({ short, library: rel, spec: JSON.parse(fs.readFileSync(repoPath(rel), "utf8")) }));

  const authored = buildAuthored();
  for (const [name, { lib, tools }] of authored) {
    const spec = lib.toSpec();
    records.push({ id: `authored/${name}/spec`, authored: name, spec: JSON.stringify(spec, null, 2) });
    specs.push({ short: name, library: `authored:${name}`, spec, lib, tools });
  }

  for (const { short, library, spec, lib, tools } of specs) {
    const sets = [...OPTION_SETS];
    if (tools) sets.push(["own-tools", { tools }], ["own-tools+editMode", { tools, editMode: true, inlineMode: true }]);
    if (OFFICIAL[short]) sets.push(...officialSets(short));
    for (const [name, options] of sets) {
      const prompt = generateSystemPrompt({ library: spec, promptOptions: options });
      // library.prompt() builds the same spec without its JSON schema; it must agree
      if (lib && lib.prompt(options) !== prompt) fail(`${short}/${name}: library.prompt() differs from generateSystemPrompt`);
      records.push({ id: `prompt/${short}/${name}`, library, options, prompt });
    }
    const cloudSets = OFFICIAL[short] ? [...CLOUD_SETS, ...OFFICIAL_CLOUD_SETS(short)] : CLOUD_SETS;
    for (const [name, set] of cloudSets) records.push(cloudRecord(`cloud/${short}/${name}`, library, spec, set));
  }

  // Definitions createLibrary() or extend() rejects: the error message.
  for (const def of DSL.failures) {
    let error;
    try {
      buildOne(def, authored).lib.toSpec();
    } catch (err) {
      error = err.message;
    }
    if (!error) fail(`failure ${def.name} did not fail`);
    records.push({ id: `authored-error/${def.name}`, failure: def.name, error });
  }

  // The flat (deprecated) form passes options inside the spec: {...spec, tools}, as the Swift and
  // Kotlin fixtures do. A spec that carries its own options is merged under promptOptions.
  for (const name of ["travel", "named-types"]) {
    const { lib, tools } = authored.get(name);
    const spec = { ...lib.toSpec(), tools };
    records.push({ id: `prompt/${name}/spec-carries-tools`, library: `authored:${name}`, specTools: tools, options: {}, prompt: generateSystemPrompt({ library: spec }) });
    records.push({ id: `prompt/${name}/spec-tools-overridden`, library: `authored:${name}`, specTools: tools, options: { tools: [] }, prompt: generateSystemPrompt({ library: spec, promptOptions: { tools: [] } }) });
  }

  // Cloud without a library: OpenUI Cloud's built-in chat library.
  for (const [name, set] of [...CLOUD_SETS, ["tools-only", { promptOptions: { tools: ["x"] } }], ["official-chat-options", { promptOptions: OFFICIAL.chat }]]) {
    records.push(cloudRecord(`cloud/builtin/${name}`, null, undefined, set));
  }
  for (const [name, spec] of Object.entries(INLINE)) {
    for (const [setName, set] of INLINE_CLOUD_SETS[name] ?? [["plain", {}]]) {
      records.push(cloudRecord(`cloud/inline/${name}/${setName}`, `inline:${name}`, spec, set));
    }
  }

  const ids = new Set();
  for (const r of records) {
    if (ids.has(r.id)) fail(`duplicate id ${r.id}`);
    ids.add(r.id);
  }
  const out = path.join(TOOL_DIR, "out", "prompts.jsonl");
  fs.mkdirSync(path.dirname(out), { recursive: true });
  fs.writeFileSync(out, records.map((r) => JSON.stringify(r).replace(/\u2028/g, "\\u2028").replace(/\u2029/g, "\\u2029")).join("\n") + "\n");
  const counts = {
    prompts: records.filter((r) => r.options).length,
    cloud: records.filter((r) => r.cloud).length,
    cloudErrors: records.filter((r) => r.cloud && r.error).length,
    specs: records.filter((r) => r.spec).length,
    failures: records.filter((r) => r.failure).length,
  };
  console.log(`${records.length} records -> ${path.relative(process.cwd(), out)}`, counts);
}

main();
