// Small text scanners used by the program generators. They only need to be good enough to
// place edits; whatever lang-core makes of the result is the ground truth.

/** Spans of string literals: [{ start, end, quote }] where text.slice(start, end) includes the quotes. */
export function stringSpans(text) {
  const spans = [];
  let i = 0;
  while (i < text.length) {
    const c = text[i];
    if (c === "/" && text[i + 1] === "/") {
      while (i < text.length && text[i] !== "\n") i++;
      continue;
    }
    if (c === '"' || c === "'") {
      const start = i++;
      while (i < text.length && text[i] !== c && text[i] !== "\n") {
        if (text[i] === "\\") i++;
        i++;
      }
      if (text[i] === c) spans.push({ start, end: i + 1, quote: c });
      i++;
      continue;
    }
    i++;
  }
  return spans;
}

/** Statements as text slices, split at newlines outside brackets and strings (ternary lines stay joined). */
export function splitStatements(text) {
  const out = [];
  let depth = 0;
  let q = null;
  let start = 0;
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if (q) {
      if (c === "\\") i++;
      else if (c === q) q = null;
      continue;
    }
    if (c === '"' || c === "'") q = c;
    else if ("([{".includes(c)) depth++;
    else if (")]}".includes(c)) depth = Math.max(0, depth - 1);
    else if (c === "\n" && depth === 0) {
      const rest = text.slice(i + 1).trimStart();
      if (rest.startsWith("?") || rest.startsWith(":")) continue;
      out.push(text.slice(start, i));
      start = i + 1;
    }
  }
  out.push(text.slice(start));
  return out.filter((s) => s.trim() !== "");
}

export const joinStatements = (stmts) => stmts.join("\n") + "\n";

/** The name a statement assigns, or null. */
export const statementName = (stmt) => /^\s*(\$?[A-Za-z_]\w*)\s*=(?!=)/.exec(stmt)?.[1] ?? null;

/** Replace spans (sorted, non-overlapping) with replacement strings. */
export function replaceSpans(text, edits) {
  let out = "";
  let at = 0;
  for (const { start, end, text: t } of [...edits].sort((a, b) => a.start - b.start)) {
    if (start < at) continue;
    out += text.slice(at, start) + t;
    at = end;
  }
  return out + text.slice(at);
}

/** Positions of number literals outside strings. */
export function numberSpans(text) {
  const strings = stringSpans(text);
  const inString = (i) => strings.some((s) => i >= s.start && i < s.end);
  const out = [];
  for (const m of text.matchAll(/(?<![\w$.])\d+(?:\.\d+)?(?:[eE][+-]?\d+)?(?![\w.])/g)) {
    if (!inString(m.index)) out.push({ start: m.index, end: m.index + m[0].length });
  }
  return out;
}

/** Insert `ref` as the first element of the root statement's first array, if there is one. */
export function addToRoot(text, ref) {
  const m = /(^|\n)(root\s*=\s*[A-Z]\w*\(\s*\[)/.exec(text);
  if (!m) return null;
  const at = m.index + m[0].length;
  const empty = /^\s*\]/.test(text.slice(at));
  return text.slice(0, at) + ref + (empty ? "" : ", ") + text.slice(at);
}
