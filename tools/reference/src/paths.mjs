import path from "node:path";
import { fileURLToPath } from "node:url";

export const TOOL_DIR = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
export const REPO_DIR = path.resolve(TOOL_DIR, "../..");
export const SPEC_DIR = path.join(REPO_DIR, "spec");
export const FIXTURES_DIR = path.join(SPEC_DIR, "fixtures", "1.0");

/** Library ids as written in corpus records: repo-relative, forward slashes. */
export const LIBRARIES = {
  fixtures: "spec/fixtures/1.0/library.json",
  chat: "spec/libraries/openui-chat.spec.json",
  playground: "spec/libraries/openui-playground.spec.json",
};

export const repoPath = (rel) => path.join(REPO_DIR, ...rel.split("/"));
