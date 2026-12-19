// Ways to cut a text into stream chunks. Cuts are made between UTF-16 code units, so a
// chunk boundary can fall inside a surrogate pair, as it can on the wire after decoding.
import { rng } from "./rng.mjs";

/** One chunk per UTF-16 code unit. */
export const perChar = (text) => Array.from({ length: text.length }, (_, i) => text[i]);

/**
 * A random chunking: chunk lengths drawn from a mix of token-like sizes (1-8), medium
 * (9-40) and the occasional long run (41-200), like a model's SSE deltas.
 */
export function randomChunks(text, seed) {
  const r = rng(seed);
  const chunks = [];
  let i = 0;
  while (i < text.length) {
    const roll = r.next();
    const len = roll < 0.7 ? r.int(1, 8) : roll < 0.95 ? r.int(9, 40) : r.int(41, 200);
    chunks.push(text.slice(i, i + len));
    i += len;
  }
  return chunks;
}
