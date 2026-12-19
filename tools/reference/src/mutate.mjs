// Mutations a model could produce, applied to a known-good program. Each takes
// (text, r, ctx) and returns the new text, or null when it does not apply.
import {
  addToRoot,
  joinStatements,
  numberSpans,
  replaceSpans,
  splitStatements,
  statementName,
  stringSpans,
} from "./textutil.mjs";

const cps = (s) => Array.from(s);

// ─── Value pools ───

export const UNICODE = [
  "👩‍👩‍👧‍👦 family",
  "🇵🇱🇯🇵 flags",
  "👍🏽 ok",
  "漢字テスト",
  "한국어 텍스트",
  "中文，标点。",
  "e\u0301te\u0301 cafe\u0301",
  "Z\u0324\u0308algo\u0301\u0327",
  "مرحبا بالعالم",
  "עברית",
  "zero\u200bwidth\u200djoin",
  "\ufeffbom start",
  "nbsp\u00a0here",
  "line\u2028sep\u2029para",
  "𝔘𝔫𝔦𝔠𝔬𝔡𝔢 𝟙𝟚𝟛",
  "Ω≈ç√∫˜µ≤≥÷",
  "ﬁ ligature ß Straße",
  "\u0000nul",
  "tab\there",
];

const EDGE_NUMBERS = [
  "1e21", "1e+21", "-0", ".5", "1.", "1e-7", "1E3", "0.1", "9007199254740993",
  "123456789012345678901234567890", "-1.5e-10", "00", "007", "0x1F", "1_000", "5e", "-.5",
  "--1", "+1", "1e400", "-1e400", "0.000001", "0.0000001", "123.456e2", "2.50", "-12",
];

const PROSE_BEFORE = [
  "Here's the UI you asked for:",
  "Sure! I'll build that. Here is the dashboard — let me know if you'd like changes.",
  "You're right, the table was wrong. Updated version:",
  "Below, x = 5 is just an example; the real program follows.",
  "I can't fetch live data, so I've used placeholders \"like this\".",
];
const PROSE_AFTER = [
  "Let me know if you want a different layout!",
  "Note: the chart uses sample data. Use `root` to change the entry.",
  "That's it — 5\" wide on mobile.",
  "```",
];

const FENCE_TAGS = ["openui-lang", "openui", "", "oui", "text", "OpenUI-Lang"];

// ─── Helpers ───

const pickString = (text, r) => {
  const spans = stringSpans(text);
  return spans.length ? r.pick(spans) : null;
};

const longString = (r, n) => {
  const parts = ["lorem ipsum ", 'quote \\" ', "back\\\\slash ", "new\\nline ", "tab\\t ", "é ", "漢 ", "😀 ", "\\u00e9 "];
  let s = "";
  while (s.length < n) s += r.pick(parts);
  return s;
};

function rootAddOrAppend(text, ref, stmt) {
  const added = addToRoot(text, ref);
  return (added ?? text).replace(/\n*$/, "\n") + stmt + "\n";
}

const container = (ctx) => (ctx.root === "Card" ? "Card" : "Stack");

// ─── Mutations ───

export const MUTATIONS = {
  truncate(text, r) {
    const c = cps(text);
    if (c.length < 4) return null;
    return c.slice(0, r.int(1, c.length - 2)).join("");
  },

  "drop-line"(text, r) {
    const lines = text.split("\n");
    const idx = lines.map((l, i) => (l.trim() ? i : -1)).filter((i) => i >= 0);
    if (idx.length < 2) return null;
    lines.splice(r.pick(idx), 1);
    return lines.join("\n");
  },

  "dup-line"(text, r) {
    const stmts = splitStatements(text);
    if (!stmts.length) return null;
    const i = r.int(0, stmts.length - 1);
    const copy = stmts[i];
    if (r.chance(0.5)) stmts.splice(i + 1, 0, copy);
    else stmts.push(copy.replace(/"([^"\\]*)"/, '"$1 (v2)"'));
    return joinStatements(stmts);
  },

  reorder(text, r) {
    const stmts = splitStatements(text);
    if (stmts.length < 2) return null;
    const mode = r.int(0, 2);
    if (mode === 0) stmts.reverse();
    else if (mode === 1) {
      const i = stmts.findIndex((s) => statementName(s) === "root");
      if (i < 0) return null;
      stmts.push(...stmts.splice(i, 1));
    } else {
      for (let i = stmts.length - 1; i > 0; i--) {
        const j = r.int(0, i);
        [stmts[i], stmts[j]] = [stmts[j], stmts[i]];
      }
    }
    return joinStatements(stmts);
  },

  "unterminated-string"(text, r) {
    const mode = r.int(0, 2);
    if (mode === 0) {
      const s = pickString(text, r);
      if (!s) return null;
      return text.slice(0, s.end - 1) + text.slice(s.end); // drop a closing quote mid-program
    }
    if (mode === 1) return text.replace(/\n*$/, "\n") + 'tail = TextContent("unfinished sentence, with a comma';
    return text.replace(/\n*$/, "\n") + 'tail = TextContent("ends mid escape \\';
  },

  fence(text, r) {
    const tag = r.pick(FENCE_TAGS);
    const before = r.pick(PROSE_BEFORE);
    const after = r.pick(PROSE_AFTER);
    const body = text.replace(/\n*$/, "");
    switch (r.int(0, 5)) {
      case 0:
        return `${before}\n\n\`\`\`${tag}\n${body}\n\`\`\`\n\n${after}\n`;
      case 1: // never closed (stream cut before the closing fence)
        return `${before}\n\`\`\`${tag}\n${body}\n`;
      case 2: {
        // two fenced blocks with prose between
        const stmts = splitStatements(body);
        const k = Math.max(1, stmts.length >> 1);
        return `${before}\n\`\`\`${tag}\n${stmts.slice(0, k).join("\n")}\n\`\`\`\nAnd the rest:\n\`\`\`${tag}\n${stmts.slice(k).join("\n")}\n\`\`\`\n`;
      }
      case 3: // code on the opener line
        return `\`\`\`${tag || "openui"} ${body}\n\`\`\`\n`;
      case 4: // inline code in prose plus a stray closing fence
        return `Use \`root\` and \`\`\`inline\`\`\` here.\n${body}\n\`\`\`\n${after}\n`;
      default: // a non-program fence first, then the program fence
        return `\`\`\`js\nconst x = Foo(1)\n\`\`\`\n${before}\n\`\`\`${tag}\n${body}\n\`\`\`\n`;
    }
  },

  comments(text, r) {
    const stmts = splitStatements(text);
    const out = [];
    for (const s of stmts) {
      if (r.chance(0.3)) out.push(r.pick(["// section", "# heading comment", "  // indented: x = Stack([])", "//", "#"]));
      out.push(r.chance(0.25) ? `${s} ${r.pick(["// trailing", "# trailing", "//no space"])}` : s);
    }
    let t = joinStatements(out);
    const sp = pickString(t, r);
    if (sp && r.chance(0.5)) t = replaceSpans(t, [{ start: sp.start, end: sp.end, text: `${sp.quote}a // b # c${sp.quote}` }]);
    return t;
  },

  unicode(text, r) {
    const spans = stringSpans(text).filter((s) => s.quote === '"');
    if (!spans.length) return null;
    const edits = [];
    for (const s of spans) if (r.chance(0.4) || edits.length === 0) edits.push({ start: s.start, end: s.end, text: JSON.stringify(r.pick(UNICODE)) });
    let t = replaceSpans(text, edits);
    if (r.chance(0.2)) t = t.replace(/\n*$/, "\n") + `naïve = TextContent("non-ASCII name")\n`;
    if (r.chance(0.2)) t = `\ufeff${t}`;
    return t;
  },

  crlf(text, r) {
    const mode = r.int(0, 2);
    if (mode === 0) return text.replace(/\n/g, "\r\n");
    if (mode === 1) return text.replace(/\n/g, () => (r.chance(0.5) ? "\r\n" : "\n"));
    return text.replace(/\n/g, () => (r.chance(0.3) ? "\r" : "\n"));
  },

  "long-string"(text, r, ctx) {
    const s = pickString(text, r);
    const n = r.int(200, ctx.maxLong ?? 2500);
    if (!s) return text.replace(/\n*$/, "\n") + `long = TextContent("${longString(r, n)}")\n`;
    return replaceSpans(text, [{ start: s.start, end: s.end, text: `"${longString(r, n)}"` }]);
  },

  numbers(text, r) {
    const spans = numberSpans(text);
    const edits = spans.filter(() => r.chance(0.5)).map((s) => ({ ...s, text: r.pick(EDGE_NUMBERS) }));
    let t = replaceSpans(text, edits);
    const list = Array.from({ length: r.int(3, 8) }, () => r.pick(EDGE_NUMBERS)).join(", ");
    t = t.replace(/\n*$/, "\n") + `$nums = [${list}]\n`;
    return t;
  },

  "deep-nesting"(text, r, ctx) {
    const d = r.int(8, 64);
    const arr = "[".repeat(d) + "1" + "]".repeat(d);
    let obj = '"leaf"';
    for (let i = 0; i < d; i++) obj = `{k${i % 3}: ${obj}, n: ${i}}`;
    const mode = r.int(0, 2);
    if (mode === 0) return text.replace(/\n*$/, "\n") + `$deep = ${arr}\n$tree = ${obj}\n`;
    if (mode === 1) {
      const c = container(ctx);
      let nest = `TextContent("bottom")`;
      for (let i = 0; i < Math.min(d, 24); i++) nest = `${c}([${nest}])`;
      return rootAddOrAppend(text, "nested", `nested = ${nest}`);
    }
    return text.replace(/\n*$/, "\n") + `$deep = ${"[".repeat(d)}1, {a: [2, {b: [3`; // ends unclosed
  },

  "ternary-split"(text, r) {
    const stmts = splitStatements(text);
    const cands = stmts
      .map((s, i) => [s, i])
      .filter(([s]) => /^\s*[A-Za-z_]\w*\s*=\s*[A-Z]\w*\(/.test(s) && statementName(s) !== null);
    if (!cands.length) return null;
    const [s, i] = r.pick(cands);
    const name = statementName(s);
    const expr = s.slice(s.indexOf("=") + 1).trim();
    const cond = r.pick(["$flag", '$tab == "b"', "$n > 2", "!$hidden", "$flag && $n >= 1"]);
    const alt = r.pick(['TextContent("fallback")', "null", expr]);
    const nested = r.chance(0.3) ? `\n  : $n == 0\n  ? TextContent("zero")\n  : ${alt}` : `\n  : ${alt}`;
    stmts[i] = `${name} = ${cond}\n  ? ${expr}${nested}`;
    const decls = [];
    if (r.chance(0.7)) decls.push(`$flag = ${r.pick(["true", "false"])}`, `$n = ${r.int(0, 4)}`, `$tab = "${r.pick(["a", "b"])}"`);
    if (r.chance(0.5)) stmts.push(...decls);
    else stmts.unshift(...decls);
    return joinStatements(stmts);
  },

  "state-binding"(text, r) {
    const n = r.int(1, 999);
    const declared = r.chance(0.7);
    const field = r.pick([
      `Input("email${n}", "you@example.com", "email", {required: true, email: true}, $email${n})`,
      `TextArea("note${n}", "Write a note", 3, null, $email${n})`,
      `Select("plan${n}", [SelectItem("a", "Plan A"), SelectItem("b", "Plan B")], "Pick one", null, $email${n})`,
    ]);
    const form = `form${n} = Form("signup${n}", Buttons([Button("Submit", Action([@ToAssistant("Submitted", "signup"), @Reset($email${n})]), "primary"), Button("Clear", @Set($email${n}, ""), "secondary")]), [FormControl("Email", ${field}, "We never share it")])`;
    const echo = `echo${n} = TextContent("You typed: " + $email${n})`;
    let t = addToRoot(text, `form${n}, echo${n}`) ?? text;
    t = t.replace(/\n*$/, "\n") + form + "\n" + echo + "\n";
    if (declared) t += `$email${n} = ${r.pick(['""', '"preset@example.com"', "null", "42"])}\n`;
    return t;
  },

  "query-mutation"(text, r) {
    const n = r.int(1, 999);
    const stmts = [
      `$q${n} = "${r.pick(["", "open", "late"])}"`,
      `data${n} = Query("list_items", {q: $q${n}, page: 1}, {rows: [{name: "Alpha", n: 3, status: "open"}, {name: "Beta", n: 1, status: "closed"}]}${r.chance(0.3) ? ", 30" : ""})`,
      `save${n} = Mutation("save_item", {name: $q${n}})`,
      `tbl${n} = Table([Col("Name", data${n}.rows.name), Col("N", data${n}.rows.n, "number")])`,
      `status${n} = TextContent("Save: " + save${n}.status + " rows: " + @Count(data${n}.rows))`,
      `go${n} = Buttons([Button("Save", Action([@Run(save${n}), @Run(data${n}), @Set($q${n}, "")]))])`,
    ];
    const extra = r.int(0, 3);
    if (extra === 1) stmts.push(`$items${n} = Query("list_items", {}, {rows: []})`, `cnt${n} = TextContent("" + @Count($items${n}.rows))`);
    if (extra === 2) stmts.push(`qa${n} = Query("t", {x: qb${n}.v}, {v: 1})`, `qb${n} = Query("t", {y: qa${n}.v}, {v: 2})`);
    if (extra === 3) stmts.push(`bad${n} = TextContent(Query("inline", {}, "x"))`);
    let t = addToRoot(text, `tbl${n}, status${n}, go${n}`) ?? text;
    if (extra === 1) t = addToRoot(t, `cnt${n}`) ?? t;
    if (extra === 3) t = addToRoot(t, `bad${n}`) ?? t;
    return t.replace(/\n*$/, "\n") + joinStatements(r.chance(0.5) ? stmts : stmts.reverse());
  },

  builtins(text, r, ctx) {
    const n = r.int(1, 999);
    const c = container(ctx);
    const stmts = [
      `rows${n} = [{name: "b", n: 2, status: "open"}, {name: "A", n: 10, status: "closed"}, {name: "é", n: "3", status: "open"}, {name: null, n: -1, status: "open"}]`,
      `sorted${n} = @Sort(@Filter(rows${n}, "status", "==", "open"), "${r.pick(["n", "name", ""])}", "${r.pick(["asc", "desc"])}")`,
      `list${n} = ${c}(@Each(sorted${n}, "r", TextContent(r.name + ": " + r.n)))`,
      `stats${n} = TextContent("sum " + @Sum(rows${n}.n) + " avg " + @Round(@Avg(rows${n}.n), 2) + " min " + @Min(rows${n}.n) + " max " + @Max(rows${n}.n) + " first " + @First(rows${n}).name + " last " + @Last(rows${n}).name)`,
      `math${n} = TextContent("" + @Abs(-3.5) + "/" + @Floor(2.7) + "/" + @Ceil(2.1) + "/" + @Count([]) + "/" + @Nope(1))`,
      `filt${n} = TextContent("" + @Count(@Filter(rows${n}, "n", ">", 1)) + " " + @Count(@Filter(rows${n}, "name", "contains", "b")))`,
    ];
    let t = addToRoot(text, `list${n}, stats${n}, math${n}, filt${n}`) ?? text;
    return t.replace(/\n*$/, "\n") + joinStatements(stmts);
  },

  actions(text, r) {
    const n = r.int(1, 999);
    const stmts = [
      `$count${n} = ${r.int(0, 5)}`,
      `btns${n} = Buttons([Button("Ask", @ToAssistant("Tell me more", "context ${n}")), Button("Open", @OpenUrl("https://example.com/a?b=${n}")), Button("Inc", @Set($count${n}, $count${n} + 1)), Button("Reset", @Reset($count${n}, $other${n})), Button("Plan", Action([@Set($count${n}, 0), @ToAssistant("done")]))])`,
      `shown${n} = TextContent("count=" + $count${n})`,
    ];
    let t = addToRoot(text, `btns${n}, shown${n}`) ?? text;
    return t.replace(/\n*$/, "\n") + joinStatements(stmts);
  },

  operators(text, r) {
    const n = r.int(1, 999);
    const exprs = [
      `1 + 2 * 3 - 4 / 2 % 3`, `"a" + 1 + 2`, `1 + 2 + "a"`, `!$x${n} && true || false`, `$x${n} == null`,
      `3 >= 2 && 2 < 1`, `"10" > "9"`, `o${n}.a.b`, `o${n}["a"]["c"]`, `arr${n}[1]`, `arr${n}[9]`, `arr${n}.length`,
      `-(-2)`, `1 / 0`, `0 / 0`, `null + 1`, `true + 1`, `"x" * 2`, `$x${n} ? "yes" : "no"`, `"a" == "a" != false`,
    ];
    const picked = Array.from({ length: r.int(3, 7) }, () => r.pick(exprs));
    const stmts = [
      `o${n} = {a: {b: "deep", c: [1, 2]}, "quoted key": 1, 2: "num key"}`,
      `arr${n} = [10, 20, 30]`,
      `ops${n} = TextContent("" + ${picked.map((e) => `(${e})`).join(' + " | " + ')})`,
      `$ops${n} = [${picked.join(", ")}]`,
    ];
    let t = addToRoot(text, `ops${n}`) ?? text;
    return t.replace(/\n*$/, "\n") + joinStatements(stmts);
  },

  "stray-tokens"(text, r) {
    const c = cps(text);
    if (c.length < 2) return null;
    const junk = [")", "]", "}", ",", ";", "@", "$", "=", "==", "(", "[", "{", "?", ":", "\\", "`", ".", "..."];
    for (let k = r.int(1, 3); k > 0; k--) c.splice(r.int(0, c.length), 0, r.pick(junk));
    return c.join("");
  },

  "prose-lines"(text, r) {
    const stmts = splitStatements(text);
    stmts.splice(r.int(0, stmts.length), 0, r.pick(PROSE_BEFORE));
    return joinStatements(stmts);
  },

  "entry-change"(text, r, ctx) {
    const stmts = splitStatements(text);
    const i = stmts.findIndex((s) => statementName(s) === "root");
    switch (r.int(0, 3)) {
      case 0: // no root statement: the first call of the root component becomes the entry
        if (i < 0) return null;
        stmts.splice(i, 1);
        return joinStatements(stmts);
      case 1:
        return `root = "${r.pick(["just text", ""])}"\n` + text;
      case 2:
        return text.replace(/(^|\n)root(\s*=)/, "$1main$2");
      default:
        return text.replace(/\n*$/, "\n") + `root = $flag ? ${ctx.root}([TextContent("A")]) : ${ctx.root}([TextContent("B")])\n$flag = true\n`;
    }
  },

  whitespace(text, r) {
    switch (r.int(0, 4)) {
      case 0:
        return text.replace(/ = /g, () => r.pick(["=", " =", "= ", "  =  ", "\t=\t"]));
      case 1:
        return text.replace(/, /g, () => r.pick([",", ",  ", ",\n  ", ", "]));
      case 2:
        return text.replace(/\n/g, () => (r.chance(0.3) ? "\n\n  \n" : "\n"));
      case 3:
        return text.split("\n").map((l) => (r.chance(0.3) ? "  " + l : l) + (r.chance(0.2) ? "   " : "")).join("\n");
      default:
        return "\n\n   " + text + "\n\n\t\n";
    }
  },

  "wrong-names"(text, r) {
    const calls = [...text.matchAll(/(?<![@\w.])([A-Z][A-Za-z0-9]*)\(/g)];
    if (!calls.length) return null;
    const m = r.pick(calls);
    const name = m[1];
    const repl = r.pick([name.toLowerCase(), name + "s", "Fancy" + name, name.slice(0, -1) || "X"]);
    return text.slice(0, m.index) + repl + text.slice(m.index + name.length);
  },

  "arg-count"(text, r) {
    const calls = [...text.matchAll(/(?<![@\w.])[A-Z][A-Za-z0-9]*\(/g)];
    if (!calls.length) return null;
    const m = r.pick(calls);
    const open = m.index + m[0].length;
    // find the matching close paren
    let depth = 1;
    let q = null;
    let i = open;
    for (; i < text.length && depth > 0; i++) {
      const c = text[i];
      if (q) {
        if (c === "\\") i++;
        else if (c === q) q = null;
      } else if (c === '"' || c === "'") q = c;
      else if ("([{".includes(c)) depth++;
      else if (")]}".includes(c)) depth--;
    }
    if (depth !== 0) return null;
    const close = i - 1;
    const extra = r.pick(['"extra"', "1, 2, 3", "null", "true", '{x: 1}', "[]"]);
    if (r.chance(0.5)) return text.slice(0, close) + (close > open ? ", " : "") + extra + text.slice(close);
    return text.slice(0, open) + text.slice(close); // no arguments at all
  },
};

export const MUTATION_KINDS = Object.keys(MUTATIONS);

/** Apply 1-3 mutations; returns { text, kinds } or null when nothing applied. */
export function mutate(text, r, ctx) {
  const want = r.chance(0.55) ? 1 : r.chance(0.6) ? 2 : 3;
  const kinds = [];
  let t = text;
  for (let tries = 0; kinds.length < want && tries < 12; tries++) {
    const kind = r.pick(MUTATION_KINDS);
    if (kinds.includes(kind)) continue;
    // A truncation or a cut-short ending goes last so the other edits still land in the text.
    if (kinds.includes("truncate")) break;
    const next = MUTATIONS[kind](t, r, ctx);
    if (next == null || next === t) continue;
    t = next;
    kinds.push(kind);
  }
  return kinds.length ? { text: t, kinds } : null;
}
