# jumpring

A private, offline-first context manager CLI (C++20, zero runtime
dependencies) for humans and AI agents: TODOs and notes, linked by
dependencies and attached to files. Binary `jumpring`, short link `jr`.

- What and why: `docs/design.org`. How: `docs/architecture.org` (layers, types,
  build order). Read the relevant section before changing behavior; don't
  re-read both docs whole at session start.
- A design decision that changes after the docs were first committed gets an
  ADR in `docs/adr/`, copied from `0000-template.org` (ADR 0001 has the
  rules).
  `design.org` is then rewritten to describe the current design and links to
  the ADR. `architecture.org` changes along with the code.
- Terms: an *item* is anything jr stores; its kind is *TODO* or *note*.

## Commands

(Available once build step 0 is done.)

- `make` / `make release`: debug and release builds
- `make test`: build and run the doctest suite
- `make compdb`: regenerate `compile_commands.json` for clangd and clang-tidy
- `make install [SHORT=name]` / `make uninstall [SHORT=name]`

## Rules

- **Never commit until Josh has reviewed every line and tried the change live.**
  He reads and understands all the code; that's why the project is in C++.
  Green tests and a clean build are necessary, not sufficient. Keep changes
  small enough to review, explain anything non-obvious, then wait for his go.
- **Conventional Commits** (`feat:`, `fix:`, `test:`, `docs:`, `refactor:`,
  `build:`, `ci:`, `chore:`), subject at most 50 characters. Enforced by
  the `commit-msg` hook.
- **Red-green-refactor** for `core` and CLI behavior: write the failing test,
  show it fail, make it pass, tidy. The platform layer is checked by CI and by
  trying it live.
- **Never lose information.** Only an explicit request, such as `none` for a
  field, may remove what's in an item's file. Every other command keeps it, even
  if jr can't read it: with a warning if the rest can still be used, else with
  an error and the file left as it was. Nothing is ever removed silently.
- **LF line endings everywhere.** Fixtures are compared byte-for-byte; a CRLF
  fixture exists only on purpose and is marked `-text` in `.gitattributes`.
- **Naming:** `snake_case` for functions, variables and files; `PascalCase` for
  types. clang-format and clang-tidy are the authority; don't hand-format
  against them.
- **Compiler floor is g++ 11.4:** no `std::format`, no C++23 (`std::expected`),
  light `<ranges>`. CI's Ubuntu 22.04 job catches violations.
- **No new dependencies.** doctest (vendored) is the only third-party code.
- **Layering:** `core` does no I/O and never reads the clock or RNG; everything
  external comes in through `Invocation`.
- **No private references in repo content.** Code, comments, commit messages
  and tracked docs never mention jr item IDs (`#A48`), untracked plan files or
  their sections ("Phase 1a from the plan"). Say what and why in place; if
  context is needed, put it in the repo or a public issue. (Example IDs in
  the design docs are made up; if one ever collides with a real item, the
  leak check says so — change the example.)
- **README and other public-facing prose are Josh's to write.** Offer
  templates, prompts or fact-checks, not finished prose.
