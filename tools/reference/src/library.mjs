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
