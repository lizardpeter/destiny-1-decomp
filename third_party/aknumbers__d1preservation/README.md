# Destiny 1 preservation

Keeping Destiny 1 (PS4, CUSA00219, patch 1.29) playable on owned media after the retirement of
the online services it depends on, by writing a server that answers what the client asks for.
The method is observation first: watch what the client refuses to proceed without, build exactly
that, serve it, verify it on the wire.

> **Governing question:** what is the next observable condition the client refuses to proceed
> without?

## State

A Guardian stands in-world, rendered, for the first time in project history (2026-08-11): a
type-9 biped in `pvp_moonbase` (activity 407) with the Ghost out. The boot ladder walks
`orbit -> 28..36` cleanly and reproducibly. See `design/GUARDIAN-IN-WORLD.md` for what is
genuinely served versus still synthetic, and `status/` for the live queue.

## Layout

| path | what |
|---|---|
| `d1-server/` | the server: a Rust workspace (GPL-2.0-or-later). Wire protocols, responder, Activity Host, offline oracles. |
| `capture-rig/` | the run/observe/pull harness: launchers, containment, live-memory tools, fixtures. |
| `design/` | protocol, format and tooling documentation, recovered from the client by static analysis and live observation. |
| `status/` | current state: the map, the queue, the lessons. |
| `d1-observe/` | conversation debugger for client/server message streams. |
| `CLAUDE.md` | the operating manual for working sessions on this tree. |

## Legality and scope

This is a preservation project on owned media. No game, patch or firmware assets are included or
redistributed; the repository contains only original code and clean-room protocol documentation,
kept deliberately separate from copyrighted content. Server code is GPL-2.0-or-later (see
`d1-server/LICENSE` and `design/licensing.md`).

## Where to start

**If you have your own copy of the game and want a working tree: `BOOTSTRAP.md`.** It is the
ordered path from a fresh clone to a first contained run - what to dump, where it goes, what to
build, every derived artifact and the one command that regenerates it, and the controls that
prove the tree is sound before you cite anything.

`status/MAP.md` explains how the pieces fit. `design/GUARDIAN-IN-WORLD.md` is the current
frontier. `status/TODO.md` is the queue.

A note on references: the docs cite the project's private working history (`historicaldocs/design/`,
`historicaldocs/status/`, run logs, dumps). Those paths are not part of this repository; the live
documents here are self-contained for current work, and the citations record provenance.
