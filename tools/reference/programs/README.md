# Extra programs

Every `*.oui` file in this folder (subfolders too) goes into the corpus as source `programs`:
streamed one character at a time, in 5 random chunkings, and as 2 mutated variants.

The library a file is checked against comes from, in order:

1. a sidecar `<name>.json` next to it: `{ "library": "chat" | "playground" | "fixtures" | "<repo-relative path>" }`,
2. a filename prefix: `chat__*.oui`, `playground__*.oui`, `fixtures__*.oui`,
3. otherwise the standard library whose components the program calls most.

The sidecar may also hold `"chunks": [...]`, the deltas exactly as a model streamed them; the
corpus then has one more record for the file with id suffix `/recorded`.

`.oui` files keep their exact bytes (see `../.gitattributes`), so CRLF and a BOM survive.

`llm/` holds real model answers recorded by [`tools/llm-capture`](../../llm-capture/README.md):
one file per call, named `<library>__<prompt>__<model>.oui`, with a sidecar carrying the
library, the model, the user message and the deltas exactly as the endpoint streamed them.
Regenerate with `node src/export.mjs --programs` there.
