# Vendored specification material

Copied unchanged from [thesysdev/openui](https://github.com/thesysdev/openui) (MIT License, Copyright (c) Thesys Inc.) so the test suites in this repository run offline:

- `language.md`, `overview.md`, `prompt.md`: the OpenUI Lang specification (1.1).
- `fixtures/1.0/`: the official conformance fixtures (59 Level 1 cases, 12 of them with Level 2 interactions).
- `libraries/openui-chat.spec.json` (84 components, root `Card`), `libraries/openui-playground.spec.json` (82 components, root `Stack`): the LibrarySpec JSON of the two standard component libraries, exported with `openuiChatLibrary.toSpec()` / `openuiLibrary.toSpec()` from the published `@openuidev/react-ui` 0.20.7.
- `libraries/prompt-options.json`: the official prompt options for both libraries (`openuiChatPromptOptions`, `openuiPromptOptions`: examples and additional rules) from the same package.

Source commit: thesysdev/openui@1934a26 (2026-12-19).
