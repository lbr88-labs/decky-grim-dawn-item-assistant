# Live Grim Dawn Integration API Implementation Plan

> For agentic workers: REQUIRED SUB-SKILL: use superpowers:subagent-driven-development or superpowers:executing-plans task by task.

**Goal:** Build a general capability-based live Grim Dawn integration service, with read-only live state and explicitly confirmed vendor assistance as its first vertical slice.

**Architecture:** A thin native hook exposes bounded versioned game-thread capabilities, discovery, snapshots, subscriptions, and typed commands. The external service owns frequently changing policies/workflows and hot-reloads them without restarting the game.

**Tech Stack:** Native C++/MSVC x64, C# relay, Python service, TypeScript/React, local JSON IPC, Windows GitHub Actions.

**Spec:** docs/superpowers/specs/2026-11-27-live-game-integration-api-design.md

## Global Constraints

- Never touch Steam, compatdata, installed files, running processes, or the active game until the user ends the session.
- Phase zero proves provenance and a real isolated x64 build.
- The hook has no policy, arbitrary execution, raw addresses, generic memory/shell/UI access, or open-ended dispatch.
- Discovery/negotiation and unsupported capabilities fail closed; limits are manifest-bound.
- External policy/workflows hot-reload; only new primitives or incompatible protocol/build changes require restart.
- Mutations use capability-specific authorization and exact game-thread revalidation.
- The first mutation release requires one explicit confirmation; no autonomous selling.

## Review Focus

- Prove real x64 PE closure, not merely source discovery.
- General discovery/subscription/lifecycle cannot assume inventory.
- Reads prove no mutation and recover from overflow/reconnect by resync.
- External workflow changes require no hook rebuild.
- Mutations reject stale identity/context and never retry uncertainty.

### Task 1: Phase-zero native hook feasibility

**Files:** research evidence, verifier/build scripts/tests, branch-only Windows workflow.

**Produces:** Pinned source/toolchain/dependency recipe and x64 PE evidence.

- [ ] RED fixtures reject wrong source, architecture, imports, exports, artifact, and closure.
- [ ] Build source Detours and pinned upstream hook in isolated Windows CI.
- [ ] Record PE architecture, exports, imports/closure, toolchain/dependencies, and hash.
- [ ] Restore ordinary CI after evidence and retain manual workflow without changing main.

### Task 2: General protocol-v2 capability service and initial telemetry

**Files:** hook integration, capability/domain schemas, C# relay, backend/integration_service.py, models/controller, protocol tests.

**Produces:** CapabilityManifest, negotiated session, request/response, subscriptions, lifecycle/resync, and initial character/context/equipment/inventory/vendor telemetry.

- [ ] RED tests cover negotiation, schema hashes, unknown capability/build, bounds, opaque identities, subscriptions, generations, overflow/backpressure/reconnect/resync, typed errors, freshness, and no-mutation spies.
- [ ] Implement closed typed hook dispatcher and bounded telemetry publisher.
- [ ] Implement external discovery/cache/subscription service with no workflow policy in the hook.
- [ ] Run hook/protocol/backend/full suites and commit.

### Task 3: External pet Cabalist policy vertical slice

**Produces:** Hot-reloadable classification proposal and reasons.

- [ ] RED golden/fuzz tests cover every protection, named exceptions, incomplete data, skills/conversions, and duplicates.
- [ ] Implement conservative external policy/read-only UI.
- [ ] Prove policy reload without hook rebuild/restart.

### Task 3B: Wine IPC bootstrap and live inventory qualification

**Produces:** Protected-at-creation IPC directories accepted by the unchanged
native verifier, followed by a real paged inventory snapshot.

- [ ] RED Windows relay test proves a pre-existing unprotected root is rejected
  and a relay-created root retains `SE_DACL_PROTECTED` under Wine.
- [ ] Create the full ephemeral tree with `D:P(A;;FA;;;OW)` at creation time;
  never repair an existing insecure directory in place.
- [ ] Rebuild/deploy with backup, restart normally, and qualify a real snapshot.

### Task 3C: Exact component quick-drop command

**Produces:** Narrow capability-specific command using Grim Dawn's own
`CursorHandlerItemMove::QuickDropInStash(unsigned int)` on the update thread.

- [ ] RED portable tests bind request/session/generation/snapshot, exact item
  IDs/fingerprints, component classification, idempotency, and open valid stash.
- [ ] RED adapter tests reject missing/wrong exports and prove no remove/add or
  raw-memory mutation path is present.
- [ ] Implement bounded per-item quick-drop, uncertain-result stop, response,
  audit, and forced post-command resnapshot.
- [ ] Build in Windows CI, deploy with rollback, and prove a real component move
  on the backed-up character before enabling vendor commands.

### Task 4: Capability-specific authorization and vendor dry-run

**Produces:** Generic short-lived single-use authorization envelope and vendor dry-run; no sale.

- [ ] RED tests bind capability, character/session, context/vendor, snapshot/generation, exact identities/fingerprints/locations/stacks, expiry/replay, and unsafe state.
- [ ] Implement external confirmation and hook-side capability validation with zero mutation.

### Task 5: One-confirmation exact-item selling and audit

**Produces:** Idempotent per-item results, append-only audit, and resnapshot/reconcile.

- [ ] RED tests cover moved/changed/protected items, vendor close, partial success, uncertainty, idempotency, no retry, and audit.
- [ ] Implement the smallest typed sell primitive and explicit batch confirmation.

### Task 6: Buyback/favorites and extensibility proof

**Produces:** Same-session buyback, external favorites, and another read-only mock domain proving generic reuse.

- [ ] RED tests cover buyback constraints, unavailable undo, favorites, stale sessions, and adding an external consumer without changing hook dispatch.
- [ ] Implement without autonomous selling.

## Final verification

- [ ] Whole-branch review confirms a general integration API rather than a selling-specific hook.
- [ ] Verify all work avoided Steam, compatdata, installed files, and running processes.
- [ ] Live validation waits for explicit gameplay-end permission and uses a backed-up disposable character.
