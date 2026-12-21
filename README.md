# jumpring

jumpring is a context manager for humans and agents to track todos and notes, simply.

<!-- TODO: Optional: badges (CI status for Windows/Linux, license). -->

<!-- TODO: Optional: a short terminal recording or screenshot showing `jr add`,
     `jr ready`, `jr show`. A recording often does more than the prose. -->

## Why

Agents need context that survives between sessions. You could use GitHub Issues or a BACKLOG file to keep track of open issues, but these quickly become unwieldy.

jumpring lets you and AI agents share memory in a context-friendly way.

## What it does

- Capture a TODO or note in one short command
- Track dependencies so "what's next" is a query
- Notes/TODOs can attach to files, and can surface when that file is opened
- Plain text (org-mode) files, one per item, editable in any editor
- Tiny, easy to remember command surface, ergonomic for humans and agents alike
- Private and offline-first; you can sync with git if you want

## Install

<!-- TODO: Two paths:
     1. Build from source: toolchain needed (g++ 11+ / MinGW g++),
        `make install`, `make install SHORT=jt`, `make uninstall [SHORT=...]`.
        Mention that the short name defaults to `jr` and why it's configurable.
     2. Release binary: put `jumpring` on PATH; optionally link or copy it
        under a short name (a copy is fine for a downloaded binary). -->

## Quick start

``` sh
jr add "Build a task tracker"
# Prints the new item's handle, let's say it's A42
jr add "Pick a name that hasn't already been taken"
# Let's say this one returns B81

jr dep A42 needs B81
# Sets "Pick a name..." as a dependency for "Build a task tracker"

jr ready
# Shows B81 "Pick a name..." as the ready item
jr done B81
# Marks "Pick a name..." as done

jr ready
# Now shows "Build a task tracker" as ready
```



## Commands

<!-- TODO: The `jr help` output, verbatim, once it exists. -->

## Storage format

<!-- TODO: one org file per item in ~/.jr/items/, JR_DIR to override,
     safe to edit by hand, `jr check` validates. Maybe a short example file. -->

## Using it with AI agents

<!-- TODO: Claude Code hook setup:
     Install the plugin, which runs `jumpring hook claude` and runs helpful
     commands for you like
     `jumpring about <file> --once <session id>` on file reads/edits.
     Scripts and hooks call `jumpring`, never the short name.
     Add jr's hook format here too.

     Also: JR_AUTHOR, `-d -` for piping text in, bare `jr` as a session start. -->

## Syncing between machines

<!-- TODO: The recipe: ~/.jr as a private git repo, synced by
     cron or a hook; the shipped .gitattributes (eol=lf, merge=union for
     items/*.org) and why; run `jr check` after a merge. -->

## Output format

<!-- TODO: Lists are TOON; pin the spec version implemented
     (v4.4 at design time — confirm when the encoder is written). Note that
     column order is stable and only ever extended. -->

## Exit codes

<!-- TODO: 0 success, 1 validation/usage, 2 ambiguous ID,
     3 ID not found (keep in sync with docs/architecture.org). -->

## Design

<!-- TODO: Pointer to docs/design.org (what & why) and docs/architecture.org (how).
     Optional: a sentence or two on the decisions you're proudest of. -->

Designed with help from Claude Opus 5.5, with every line of code meticulously reviewed by a human.

## Building and testing

<!-- TODO: `make`, `make test`, `make compdb`; enabling the hook with
     `git config core.hooksPath .githooks`; zero runtime dependencies, doctest
     vendored. -->

## License

Licensed under the MIT License.
