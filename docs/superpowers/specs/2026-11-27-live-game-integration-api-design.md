# Live Grim Dawn Integration API Design

Date: 2026-11-27

Status: Approved for staged implementation

## Product

Build a general, extensible local integration service through which the assistant can inspect live Grim Dawn state and invoke explicitly supported game interactions while the user plays. Inventory inspection and one-confirmation vendor selling are the first vertical slice, not the architecture or endpoint.

Repository work, isolated CI builds, and tests may proceed while the user plays. Nothing may be deployed, injected, copied into compatdata, or exercised against the running game until the user explicitly ends the session. Eventual live validation uses a backed-up disposable test character.

## Phase-zero feasibility gate

Locate the exact maintainable source for ItemAssistantHook_x64.dll at Item Assistant 1.5.9816.11710, commit f677830c7c46115f66846dcc829dc322f523c427, verify provenance/license, and prove an isolated reproducible x64 build. Record compiler, SDK, ATL, Boost, Detours, PE architecture, exports, imports/dependency closure, and artifact hash. If this cannot be established, stop; do not substitute screen automation, generic memory scanning, pointer scripts, or save-only approximations.

## Architecture

### Thin game-side capability bridge

The injected hook is a small, stable, versioned RPC/telemetry boundary. It performs only bounded allowlisted game-thread observations and interactions. It does not contain assistant policy, classification, build logic, protection rules, workflows, or orchestration.

At connection it returns a bounded capability manifest containing protocol range, hook/game build, session ID, schema hashes, limits, supported state domains, commands, events/subscriptions, authorization modes, and per-capability freshness/rate/payload/context requirements. Clients negotiate compatible protocol and schemas. Unknown versions, schemas, capabilities, verbs, fields, builds, or limits fail closed.

Initial and future state domains may include character/build/stats, skills/devotions, equipment/inventory/stash/vendor state, location/map/difficulty, quests, nearby entities/loot, modal/combat/save/transfer state, and other separately researched safe telemetry. Inclusion in this taxonomy is not implementation authorization.

Initial typed interaction primitives include exact-item move/equip/sell/use/buyback only where individually proven safe. Future interactions follow the same capability-specific authorization model; there is no generic action endpoint.

The hook never exposes arbitrary code execution, raw addresses, generic memory read/write, shell commands, unconstrained UI automation, or an open-ended dispatcher. Identities are opaque, session-scoped, fingerprint/generation-bound, and never pointers.

### External integration service

The Decky/backend layer owns discovery, handshake, subscriptions, telemetry caching, classification, build planning, protected-item policy, assistant workflows, confirmation UX, authorization issuance, audit presentation, and reconciliation. These rules and workflows hot-reload without restarting Grim Dawn.

Replacing the hook and restarting the game is required only for a genuinely new low-level primitive, incompatible protocol/schema or game-build support, or hook replacement—not for new high-level assistant logic using existing capabilities.

### Local transport

IPC uses atomic local files, owner-only 0700 directories and 0600 files, GUID messages, strict bounded JSON schemas, age/replay rejection, idempotency keys, and build/protocol/session handshakes. Telemetry subscriptions have sequence/generation counters, overflow signaling, resynchronization, and backpressure.

## Phase-one general API proof

Phase one proves capability discovery and negotiation; lifecycle and opaque identities; request/response plus subscriptions; consistency, overflow, reconnect, and resync; typed errors and bounds; and no-mutation reads. Initial domains are character summary/stats/skills, location/difficulty/context, equipment/bags, and vendor state.

Every snapshot includes protocol, builds, session, snapshot, generation, capture time, and freshness. Inventory descriptors include exact location/stack, opaque ID, record/fingerprint/affixes/component/augment, rarity/type/protection flags, displayed stats, and skill modifiers.

## First vertical slice: protected vendor assistance

Before vendor assistance, the first mutation proof is a bounded
`move_components_to_open_stash` command. It classifies only descriptors whose
record/type metadata proves they are crafting components or reagents, requires
the corresponding stash UI to be open and a destination sack to be valid, and
invokes Grim Dawn's own `CursorHandlerItemMove::QuickDropInStash` operation for
each exact session-scoped item ID on the game update thread. It must not compose
raw remove/add calls or write game memory. The command returns per-item results,
never retries an uncertain result, and reconciles against a fresh inventory
snapshot. Unknown item types stay in the character inventory.

On Wine, every IPC directory must be created with the protected owner-only
Windows descriptor at creation time. Existing unprotected directories fail
closed; the native verifier is not weakened. The integration tree is ephemeral
and may be recreated only after confirming it contains no live requests.

External policy classifies inventory as upgrade, keep, other-build, protected, or sell-candidate, initially for the pet Cabalist. Hard protections cover quest/bound/equipped/locked/favorite items; materials/components/blueprints/notes/augments/consumables/keys/currency; sets/legendaries/epics/MIs/double-rares/ascendant; pet and relevant skill/mastery/conversion modifiers; Salt Bag, Marrow Band, Mark of Broken Oaths; future build targets; and best/only stored copies. Unknown or incomplete descriptors are protected.

The user reviews a vendor batch with reasons. One explicit confirmation produces a short-lived capability-specific authorization token. Before each sale the hook revalidates protocol/build, character/session, vendor session, snapshot/generation, exact instance/fingerprint/location/stack, tradeability, protections, modal/combat/save/transfer state, freshness, and idempotency. It never acts on whatever is now in a slot.

Results are per item. Partial or uncertain mutations are never automatically retried; resnapshot and reconcile. There is no guaranteed rollback. Append-only audit records validation/results without pointers or secrets. Buyback is offered only when the same vendor session proves fingerprints and sufficient iron.

## Stages and verification

0. Provenance and reproducible x64 build.
1. General discovery, handshake, subscriptions, lifecycle, and initial read-only domains.
2. External pet Cabalist recommendations.
3. Generic capability authorization plus vendor dry-run.
4. One-confirmation exact-item selling and audit.
5. Conditional buyback and external favorites.

Stop before autonomous selling. Tests cover negotiation, schemas/bounds/backpressure, reconnect/resync, opaque identity, unsupported capabilities, no-mutation reads, telemetry goldens, protection policy, malformed/stale/replay fuzzing, capability authorization, context changes, partial timeout/build mismatch, idempotency, and audit.
