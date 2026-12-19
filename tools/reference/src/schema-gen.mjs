// Random programs built from a LibrarySpec's JSON Schema: every component, positional
// arguments in schema key order, child components as their own statements or inline,
// $bindings on bindable props, actions, and now and then the language features a model uses
// (state, Query/Mutation, built-ins, ternaries). Mostly valid, sometimes not (bad enum
// values, wrong types, missing required arguments), like real model output.
import { UNICODE } from "./mutate.mjs";
import { addToRoot } from "./textutil.mjs";

function shuffle(xs, r) {
  const a = [...xs];
  for (let i = a.length - 1; i > 0; i--) {
    const j = r.int(0, i);
    [a[i], a[j]] = [a[j], a[i]];
  }
  return a;
}

const WORDS = [
  "Revenue", "Orders", "Active users", "Q3 plan", "Inbox", "Tickets", "Weather", "Lisbon",
  "Settings", "Team", "Billing", "Overview", "Status: ok", "Top products", "Notes", "Roadmap",
];
const TEXTS = [
  "Monthly revenue grew 12% over last quarter.",
  "Shipping takes 2–4 business days.",
  "Use the form below to update your profile.",
  "**Bold** and _italic_ markdown with a [link](https://example.com).",
  'She said \\"hello\\" and left.',
  "Line one\\nLine two",
  "Path C:\\\\Users\\\\demo",
  "",
];
const URLS = ["https://example.com/a.png", "https://images.example.org/photo?id=42&w=640", "/local/img.jpg"];
const NUMBERS = ["0", "1", "2", "3", "12", "42", "100", "2.5", "-4", "0.75", "1e3", "1500000", ".5"];

export function generateProgram(lib, r) {
  const defs = lib.schema.$defs;
  const components = new Set(Object.keys(lib.spec.components));
  const bindable = Object.fromEntries(
    Object.entries(lib.spec.components).map(([name, { signature }]) => [
      name,
      new Set([...signature.matchAll(/(\w+)\??: \$binding</g)].map((m) => m[1])),
    ]),
  );
  const statements = [];
  const used = new Set(["root"]);
  const states = new Map();
  let budget = r.int(6, 40); // component calls left
  const fresh = (base) => {
    let name = base.charAt(0).toLowerCase() + base.slice(1);
    for (let i = 2; used.has(name); i++) name = `${base.charAt(0).toLowerCase()}${base.slice(1)}${i}`;
    used.add(name);
    return name;
  };
  const stateVar = (base) => {
    const name = `$${base}${r.int(1, 9)}`;
    if (!states.has(name)) states.set(name, r.chance(0.75));
    return name;
  };

  const text = () => {
    if (r.chance(0.08)) return JSON.stringify(r.pick(UNICODE));
    if (r.chance(0.4)) return JSON.stringify(r.pick(WORDS));
    return `"${r.pick(TEXTS)}"`;
  };

  function action() {
    const one = () =>
      r.pick([
        () => `@ToAssistant(${text()})`,
        () => `@ToAssistant(${text()}, ${text()})`,
        () => `@OpenUrl("${r.pick(URLS)}")`,
        () => `@Set(${stateVar("sel")}, ${text()})`,
        () => `@Reset(${stateVar("sel")})`,
      ])();
    return r.chance(0.6) ? one() : `Action([${Array.from({ length: r.int(1, 3) }, one).join(", ")}])`;
  }

  const refName = (ref) => ref?.split("/").pop();

  function component(name, depth) {
    budget--;
    const def = defs[name] ?? { properties: {} };
    const props = Object.entries(def.properties ?? {});
    const required = new Set(def.required ?? []);
    const args = [];
    for (const [key, schema] of props) {
      const req = required.has(key);
      if (!req && !r.chance(0.45)) {
        args.push(undefined);
        continue;
      }
      if (req && r.chance(0.01)) {
        args.push(r.chance(0.5) ? "null" : undefined); // a required argument missing
        continue;
      }
      args.push(value(schema, depth + 1, { key, component: name }));
    }
    while (args.length && args[args.length - 1] === undefined) args.pop();
    const out = args.map((a) => (a === undefined ? "null" : a));
    if (r.chance(0.01)) out.push(text()); // excess argument
    return `${name}(${out.join(", ")})`;
  }

  /** A child component: an inline call or a reference to a new statement. */
  function child(name, depth) {
    if (depth > 7 || (budget <= 0 && depth > 4)) return null;
    const call = component(name, depth);
    if (r.chance(0.65)) {
      const id = fresh(name);
      statements.push(`${id} = ${call}`);
      return id;
    }
    return call;
  }

  function componentFrom(schema, depth) {
    if (schema.$ref) return child(refName(schema.$ref), depth);
    if (schema.anyOf) {
      const refs = schema.anyOf.map((s) => refName(s.$ref)).filter((n) => components.has(n));
      if (refs.length) return child(r.pick(refs), depth);
    }
    return child(r.pick([...components].filter((n) => n !== lib.root || r.chance(0.2))), depth);
  }

  function value(schema, depth, where = {}) {
    if (where.component && bindable[where.component]?.has(where.key) && r.chance(0.8))
      return stateVar(where.key);
    if (where.key === "action") return action();
    if (where.key === "children" || where.key === "content") {
      const items = schema.items ?? {};
      const n = budget > 0 ? r.int(1, 4) : 1;
      const kids = Array.from({ length: n }, () => componentFrom(items, depth)).filter(Boolean);
      if (r.chance(0.015)) kids.push("missingRef");
      return `[${kids.join(", ")}]`;
    }
    if (schema.$ref) {
      const name = refName(schema.$ref);
      if (components.has(name)) return child(name, depth) ?? "null";
      return action();
    }
    if (schema.anyOf) {
      const comp = schema.anyOf.some((s) => components.has(refName(s.$ref)));
      if (comp) return componentFrom(schema, depth) ?? "null";
      return value(r.pick(schema.anyOf), depth, {});
    }
    if (schema.enum) {
      if (r.chance(0.015)) return '"not-an-option"';
      return JSON.stringify(r.pick(schema.enum));
    }
    switch (schema.type) {
      case "string":
        if (r.chance(0.01)) return r.pick(NUMBERS);
        if (/src|url|href|image/i.test(where.key ?? "")) return `"${r.pick(URLS)}"`;
        return text();
      case "number":
      case "integer":
        if (r.chance(0.01)) return '"12"';
        return r.pick(NUMBERS);
      case "boolean":
        return r.pick(["true", "false"]);
      case "array": {
        const items = schema.items ?? {};
        if (refName(items.$ref) && components.has(refName(items.$ref))) {
          const n = budget > 0 ? r.int(1, 4) : 1;
          return `[${Array.from({ length: n }, () => child(refName(items.$ref), depth) ?? "null").join(", ")}]`;
        }
        if (r.chance(0.01)) return text(); // a bare value where a list belongs
        const n = r.int(0, 5);
        return `[${Array.from({ length: n }, () => value(items, depth + 1, {})).join(", ")}]`;
      }
      case "object": {
        const props = Object.entries(schema.properties ?? {});
        if (!props.length) return r.pick(["{}", "{a: true, b: false}"]);
        const kept = props.filter(([k]) => (schema.required ?? []).includes(k) || r.chance(0.4));
        return `{${kept.map(([k, s]) => `${k}: ${value(s, depth + 1, { key: k })}`).join(", ")}}`;
      }
      default:
        // `any`: data, a list, a component or an expression
        return r.pick([
          () => text(),
          () => r.pick(NUMBERS),
          () => `[${Array.from({ length: r.int(1, 4) }, () => r.pick(NUMBERS)).join(", ")}]`,
          () => `[${Array.from({ length: r.int(1, 3) }, () => text()).join(", ")}]`,
          () => `@Count([1, 2, 3])`,
          () => stateVar("v"),
          () => `${text()} + " " + ${r.pick(NUMBERS)}`,
        ])();
    }
  }

  const rootCall = component(lib.root, 0);
  const extraRefs = [];
  // Language features on top of the components.
  if (r.chance(0.25)) {
    const n = r.int(1, 99);
    statements.push(
      `data${n} = Query("list_rows", {q: ${stateVar("q")}}, {rows: [{label: "a", value: 1}, {label: "b", value: 2}]})`,
      `save${n} = Mutation("save_row", {id: 1})`,
      `rowsText${n} = TextContent("rows: " + @Count(data${n}.rows) + ", saved: " + save${n}.status)`,
    );
    extraRefs.push(`rowsText${n}`);
  }
  if (r.chance(0.2)) {
    const n = r.int(1, 99);
    statements.push(
      `items${n} = [{t: "x", n: 3}, {t: "y", n: 1}, {t: "z", n: 2}]`,
      `list${n} = @Each(@Sort(items${n}, "n", "desc"), "it", TextContent(it.t + " " + it.n))`,
    );
    extraRefs.push(`list${n}`);
  }
  if (r.chance(0.15) && statements.length) {
    const i = r.int(0, statements.length - 1);
    const [name, ...rest] = statements[i].split(" = ");
    if (name && !name.startsWith("$") && /^[A-Z]/.test(rest.join(" = ")))
      statements[i] = `${name} = ${stateVar("show")}\n  ? ${rest.join(" = ")}\n  : null`;
  }

  // Order: root first (as models write it) or somewhere else; states first or last.
  const ordered = r.chance(0.8) ? statements : shuffle(statements, r);
  const lines = [`root = ${rootCall}`, ...ordered];
  if (r.chance(0.15)) lines.push(lines.shift());
  const decls = [...states].filter(([, declared]) => declared).map(([n]) => `${n} = ${r.pick(['""', "null", "true", "false", '"a"', "0", "[]", "{}"])}`);
  if (r.chance(0.5)) lines.unshift(...decls);
  else lines.push(...decls);
  let program = lines.join("\n") + "\n";
  for (const ref of extraRefs) program = addToRoot(program, ref) ?? program;
  return program;
}
