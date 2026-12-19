// Copies the captures where the rest of the repo uses them.
//
//   node src/export.mjs [--programs] [--replays] [--replay-count=12]
//
// --programs  every capture -> tools/reference/programs/llm/<library>__<promptId>__<model>.oui
//             (the exact streamed text) + a sidecar .json with the library and the recorded deltas,
//             so `npm run corpus` adds a `/recorded` record with the model's own chunk boundaries.
// --replays   valid game captures -> unreal/AshlarDemo/Replays/<promptId>.json: the demo's own
//             flows first, then the richest of the rest; per prompt the richest model's version
//             (the capture record unchanged; see the README there).
import fs from "node:fs";
import path from "node:path";
import { REPO_DIR } from "./lib.mjs";
import { loadCaptures, verdict } from "./validate.mjs";

const args = Object.fromEntries(process.argv.slice(2).map((a) => {
  const [k, ...v] = a.replace(/^--/, "").split("=");
  return [k, v.length ? v.join("=") : true];
}));

const captures = loadCaptures();

if (args.programs) {
  const dir = path.join(REPO_DIR, "tools", "reference", "programs", "llm");
  fs.rmSync(dir, { recursive: true, force: true });
  fs.mkdirSync(dir, { recursive: true });
  for (const c of captures) {
    const base = path.join(dir, `${c.library}__${c.id}`);
    fs.writeFileSync(`${base}.oui`, c.chunks.join(""));
    const sidecar = { library: c.library, model: c.model, user: c.user, followUp: c.history.length > 0, chunks: c.chunks };
    fs.writeFileSync(`${base}.json`, JSON.stringify(sidecar, null, 1) + "\n");
  }
  console.log(`programs: ${captures.length} files in ${path.relative(REPO_DIR, dir)}`);
}

/** Distinct component types in an evaluated tree. */
function componentTypes(node, out = new Set()) {
  if (Array.isArray(node)) for (const n of node) componentTypes(n, out);
  else if (node && typeof node === "object") {
    if (typeof node.type === "string" && node.props) out.add(node.type);
    for (const v of Object.values(node)) componentTypes(v, out);
  }
  return out;
}

// The panels the demo walks through, in order.
const DEMO_FLOWS = [
  "game-lantern-forge", "game-sword-compare", "game-quest-log", "game-settings",
  "game-shop", "game-inventory", "game-leaderboard", "game-patch-notes",
];

const RICH = /Chart$|^Form$|^Table$|^Tabs$|^Steps$|^Accordion$|^Carousel$|^Slider$|^SwitchGroup$|^Modal$/;

if (args.replays) {
  const count = Number(args["replay-count"] ?? 12);
  const scored = captures
    .filter((c) => c.game && c.finishReason === "stop")
    .map((c) => ({ c, v: verdict(c) }))
    .filter(({ v }) => v.valid && v.rootRendered)
    .map(({ c, v }) => {
      const types = [...componentTypes(v.final.root)];
      const rich = types.filter((t) => RICH.test(t)).length;
      return { c, types, score: types.length + 2 * rich };
    })
    .sort((a, b) => b.score - a.score || a.c.id.localeCompare(b.c.id));
  // One capture per prompt, the richest of the models' versions; the demo flows first.
  const picked = [];
  const seen = new Set();
  const order = [
    ...DEMO_FLOWS.map((id) => scored.find((s) => s.c.promptId === id)).filter(Boolean),
    ...scored,
  ];
  for (const s of order) {
    if (seen.has(s.c.promptId)) continue;
    seen.add(s.c.promptId);
    picked.push(s);
    if (picked.length === count) break;
  }
  const dir = path.join(REPO_DIR, "unreal", "AshlarDemo", "Replays");
  fs.mkdirSync(dir, { recursive: true });
  for (const f of fs.readdirSync(dir)) if (f.endsWith(".json")) fs.rmSync(path.join(dir, f));
  for (const { c, types, score } of picked) {
    fs.writeFileSync(path.join(dir, `${c.promptId}.json`), JSON.stringify(c, null, 1) + "\n");
    console.log(`replay ${c.promptId} (${c.model}, ${c.library}): score ${score}, ${c.chunks.length} deltas, ${types.join(" ")}`);
  }
}
