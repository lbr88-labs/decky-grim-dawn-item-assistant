# Live Inventory Assisted Selling Design

Date: 2026-11-27

Status: Approved for staged implementation

## Goal and boundary

Expose the active Grim Dawn character's live equipment, bags, stats, location, and vendor context to the Decky overlay, classify items for the pet Cabalist build, and offer a reviewed vendor batch. The first mutation-capable release requires one explicit confirmation for each proposed batch. Fully autonomous selling is outside this design.

Repository work, isolated builds, and tests may proceed while the user plays. Nothing may be deployed, injected, copied into compatdata, or tested against the running game until the user says the session is over. Eventual live validation uses a backed-up disposable test character, never the active character.

## Phase-zero feasibility gate

The repository contains Item Assistant integration and a compiled `ItemAssistantHook_x64.dll`, but not its maintainable source. Before product implementation, locate the exact upstream hook source corresponding to Item Assistant `1.5.9816.11710` / source commit `f677830c7c46115f66846dcc829dc322f523c427`, document provenance and license, and prove an isolated reproducible x64 build. Compare the rebuilt binary's architecture, exports, dependencies, and build inputs with the shipped hook. Byte identity is desirable but not required when build timestamps or toolchains differ.

If source provenance or buildability cannot be established, stop. Do not substitute screen automation, generic memory scanners, pointer-chain scripts, save-only approximations, or modification of the active installation.

## Architecture

Extend the actual game-side injected hook with protocol v2. The hook owns game-thread reads and narrowly allowlisted vendor mutations. The existing Item Assistant bridge and Decky backend relay local file messages but never expose raw pointers.

IPC remains local file IPC with atomic rename, owner-only `0700` directories and `0600` files, GUID request names, strict schemas, request age limits, replay rejection, bounded JSON, build/version handshake, and append-only mutation audit. Every response includes protocol, game build, hook build, session ID, snapshot ID, generation, and capture time.

### Thin stable capability bridge

The injected hook is a thin, stable, versioned capability/RPC bridge, not the home of assistant policy. It publishes a bounded capability manifest and negotiates compatible protocol versions before accepting requests. Unsupported protocol versions, builds, capabilities, verbs, fields, or limits fail closed.

The allowlist contains only typed game-thread primitives needed by inventory workflows: bounded snapshots and exact-item operations such as move, equip, sell, use, and same-session buyback where each primitive is proven safe and appropriate. Every mutation uses session-scoped opaque IDs and revalidates the exact item, fingerprint, generation, location, stack, character, session, and contextual preconditions on the game thread.

The hook never exposes arbitrary code execution, raw memory addresses, generic shell commands, generic memory read/write, unconstrained UI automation, or an open-ended method dispatcher. Capability and payload limits are compile-time bounded and reported through the manifest.

Classification, build plans, protected-item policy, proposal generation, confirmation workflows, audit presentation, and orchestration live in the Decky/backend layer. Those external rules and workflows hot-reload without restarting Grim Dawn. Replacing the injected DLL and restarting the game is required only for a new low-level primitive or an incompatible hook protocol/game-build change.

## Read-only snapshot

Snapshot context includes character identity, location, difficulty, vendor-session identity and open state, modal/save/transfer state, and combat state. Character data includes primary stats, resistances, skills/masteries, and currency.

Items include equipment slot or bag index/position, stack count, opaque session-scoped instance ID, record, seed/fingerprint, prefix, suffix, modifier, component, augment, rarity, set/monster-infrequent/quest/bound/locked/favorite flags, displayed stats, and skill modifiers. Instance IDs are never pointers and become invalid when the session changes.

Read operations assert no mutation: no inventory moves, sales, database writes, save requests, or vendor calls.

## Classification

The overlay classifies each item as `upgrade`, `keep`, `other-build`, `protected`, or `sell-candidate`, with machine-readable reasons. Initial scoring is build-aware for the pet Cabalist plan and conservative when data is incomplete.

Hard protections include:

- quest, bound, equipped, locked, or favorite items;
- components, materials, blueprints, notes, augments, consumables, keys, and currency;
- sets, legendaries, epics, monster infrequents, double rares, and ascendant items;
- Bonus to All Pets, relevant mastery/skill bonuses, pet-relevant conversion, and relevant modifiers;
- named `Salt Bag`, `Marrow Band`, and `Mark of Broken Oaths`;
- future Notion build targets once synchronized;
- the best or only stored copy when duplicate awareness is available.

Unknown item types, missing descriptors, classifier errors, and version mismatch are protected.

## Confirmed vendor transaction

The user opens a vendor. The overlay shows the proposed batch, every item, and reasons. One explicit confirmation obtains a short-lived preflight/commit token bound to protocol/build, character/session, vendor session, snapshot/generation, exact item instances, fingerprints, bag/slot positions, stacks, and expiry.

Before each sale, the hook revalidates all bindings plus tradeability, protection flags, vendor-open state, combat/modal/save/transfer state, freshness, and idempotency. It never sells “whatever is now in this slot.” A stale, moved, changed, replayed, malformed, or already-processed item fails closed. Results are per-item; partial batches are reported precisely. Uncertain mutations are never automatically retried—resnapshot and reconcile.

There is no guaranteed rollback. Append-only audit records request, validations, per-item result, value, and resulting generation without raw pointers or secrets. Buyback is offered only when the same vendor session proves exact fingerprints in buyback and sufficient iron; otherwise the UI states that undo is unavailable.

## Stages

0. Hook-source provenance and reproducible build.
1. Read-only live equipment, bag, stats, location, and vendor snapshots.
2. Conservative pet Cabalist recommendations and protection reasons.
3. Vendor dry-run with no mutation.
4. Explicitly confirmed selling with preflight/commit tokens and audit.
5. Buyback assistance and persistent favorites.

Stop after stage 5. Autonomous selling requires a separate design and approval.

## Verification

Tests cover schema/version/bounds, golden item descriptors, classifier outcomes, every hard-protection class and named exception, malformed/stale/replayed IPC, inventory mutation between preflight and commit, vendor/session closure, combat/modal/save/transfer state, partial batches, timeouts, build mismatch, idempotency, and no-mutation read assertions. Fuzz inputs must fail closed.
