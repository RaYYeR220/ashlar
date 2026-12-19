import "./env.mjs";
import fs from "node:fs";
import * as z from "zod/v4";
import {
  createLibrary,
  createParser,
  createStreamingParser,
  defineComponent,
  markReactive,
} from "@openuidev/lang-core";
import { repoPath } from "./paths.mjs";

/** Implementations of the custom functions a LibrarySpec declares; a client supplies them. */
export const FUNCTIONS = {
  Upper: ({ text }) => String(text ?? "").toUpperCase(),
};

const cache = new Map();

/**
 * Build everything the summary needs from a LibrarySpec JSON file, exactly as the official
 * conformance runner does for spec/fixtures/1.0/library.json:
 *  - parsing uses the spec's JSON Schema as it is;
 *  - evaluation only needs each component's prop keys, with the reactive mark on the props
 *    whose signature prints `$binding<`.
 *
 * `id` is the repo-relative path of the spec (the `library` field of corpus records).
 */
export function loadLibrary(id) {
  if (cache.has(id)) return cache.get(id);
  const spec = JSON.parse(fs.readFileSync(repoPath(id), "utf8"));
  const schema = spec.schema;

  const library = {
    ...createLibrary({
      components: Object.entries(spec.components).map(([name, { signature, description }]) => {
        const bindable = new Set([...signature.matchAll(/(\w+)\??: \$binding</g)].map((m) => m[1]));
        const props = Object.keys(schema.$defs[name].properties ?? {}).map((key) => {
          const s = z.any();
          if (bindable.has(key)) markReactive(s);
          return [key, s];
        });
        return defineComponent({
          name,
          description,
          props: z.object(Object.fromEntries(props)),
          component: null,
        });
      }),
      root: spec.root,
    }),
    toJSONSchema: () => schema,
  };

  const functions = Object.fromEntries(
    Object.entries(schema.functions ?? {}).map(([name, f]) => [name, { ...f, fn: FUNCTIONS[name] }]),
  );
  const actionParams = Object.fromEntries(
    Object.entries(schema.actions ?? {}).map(([name, a]) => [
      name,
      Object.keys(a.params.properties ?? {}),
    ]),
  );

  const parser = createParser(schema, spec.root);
  const lib = {
    id,
    spec,
    schema,
    root: spec.root,
    library,
    functions,
    actions: schema.actions,
    actionParams,
    parse: (text) => parser.parse(text),
    streamingParser: () => createStreamingParser(schema, spec.root),
  };
  cache.set(id, lib);
  return lib;
}

/** Library ids by short name, for sidecars and filename prefixes. */
export const LIBRARY_ALIASES = {
  chat: "spec/libraries/openui-chat.spec.json",
  playground: "spec/libraries/openui-playground.spec.json",
  fixtures: "spec/fixtures/1.0/library.json",
};

export const resolveLibraryId = (name) => LIBRARY_ALIASES[name] ?? name;

const COMPONENT_CALL = /(^|[^@\w.])([A-Z][A-Za-z0-9_]*)\(/g;

/**
 * The standard library (chat or playground) whose components a program uses most; ties go to
 * chat when the program starts at `root = Card(`, else playground. Returns the library id and
 * the share of called component names that library knows.
 */
export function chooseStandardLibrary(text) {
  const called = new Set(
    [...text.matchAll(COMPONENT_CALL)].map((m) => m[2]).filter((n) => n !== "Query" && n !== "Mutation"),
  );
  const known = (id) => {
    const names = loadLibrary(id).spec.components;
    return [...called].filter((n) => n in names).length;
  };
  const chat = known(LIBRARY_ALIASES.chat);
  const playground = known(LIBRARY_ALIASES.playground);
  let id;
  if (chat !== playground) id = chat > playground ? LIBRARY_ALIASES.chat : LIBRARY_ALIASES.playground;
  else if (/(^|\n)\s*root\s*=\s*Card\(/.test(text)) id = LIBRARY_ALIASES.chat;
  else id = LIBRARY_ALIASES.playground;
  return { id, coverage: called.size ? Math.max(chat, playground) / called.size : 0 };
}
