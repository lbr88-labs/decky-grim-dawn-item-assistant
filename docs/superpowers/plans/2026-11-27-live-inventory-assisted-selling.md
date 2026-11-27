# Live Inventory Assisted Selling Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a maintainable protocol-v2 live inventory pipeline and explicitly confirmed vendor selling for the pet Cabalist build.

**Architecture:** The injected Grim Dawn hook is a thin stable capability/RPC bridge that performs only bounded, allowlisted game-thread primitives. Item Assistant and Decky relay strictly validated local-file IPC; all classification, build policy, protection rules, workflows, and orchestration remain hot-reloadable outside the game.

**Tech Stack:** C#/.NET x64 hook and Item Assistant bridge, Python Decky backend, TypeScript/React overlay, local JSON file IPC, Python and UI tests.

**Spec:** `docs/superpowers/specs/2026-11-27-live-inventory-assisted-selling-design.md`

## Global Constraints

- Do not touch Steam, compatdata, installed files, running processes, or the active game until the user explicitly ends the session.
- Phase zero is a hard gate: stop if maintainable source provenance and an isolated x64 rebuild of `ItemAssistantHook_x64.dll` cannot be established.
- Never use screen automation, generic memory scanning, raw pointers, pointer chains, or save parsing as a substitute for live state.
- Protocol v2 uses atomic local files, `0700` directories, `0600` files, GUIDs, strict bounded schemas, request age and replay checks, and build/version/session handshakes.
- The hook exposes a bounded capability manifest plus typed snapshot and exact-item move/equip/sell/use/buyback primitives; it exposes no arbitrary execution, raw addresses, shell commands, generic memory access, unconstrained UI operations, or open-ended dispatch.
- Protocol negotiation and unsupported capabilities fail closed; external policies hot-reload without restarting the game, while only new primitives or incompatible hook protocol/build changes require restart.
- The first mutation-capable release requires one explicit batch confirmation; no autonomous selling.
- Fail closed on incomplete descriptors, build mismatch, stale/moved items, vendor/session changes, combat/modal/save/transfer state, malformed/replayed requests, and uncertain mutations.
- No guaranteed rollback; use append-only audit and conditional same-session buyback only.
- Eventual live validation uses a backed-up disposable character after gameplay ends, never the active character.

## Review Focus

- A source tree that merely contains a similarly named hook must not satisfy phase zero; Task 1 verifies tag/commit provenance, project output, architecture, exports, dependencies, and license.
- Read-only requests must not invoke game mutation or save paths; Task 2 has explicit no-mutation assertions.
- Incomplete item metadata must classify protected rather than sellable; Task 3 golden and fuzz tests cover missing and unknown fields.
- Moving an item or changing vendor/session between preflight and commit must reject that item; Tasks 4 and 5 exercise exact bindings and generation changes.
- A partial timeout must never retry uncertain sales; Task 5 verifies idempotency, per-item outcomes, audit, and reconciliation behavior.
- External classifier or workflow changes must not require a hook rebuild; Tasks 2 and 3 test the manifest boundary and policy separation.

---

### Task 1: Phase-zero hook-source feasibility

**Files:**
- Create: `docs/research/item-assistant-hook-source.md`
- Create: `scripts/verify-hook-source.sh`
- Create: `tests/test_hook_source.py`
- Optionally create: `vendor/item-assistant-hook/README.md` and reproducible source-acquisition metadata; do not vendor binaries or unlicensed source.

**Interfaces:**
- Produces: documented exact source repository/tag/commit/license and `scripts/verify-hook-source.sh SOURCE_ROOT OUTPUT_DIR`, which builds the x64 hook in isolation and verifies the expected DLL architecture, exports, and dependency allowlist.

- [ ] Write a failing fixture-backed test proving that a missing/wrong project, x86 output, unexpected import, or wrong artifact name is rejected.
- [ ] Run `python3 -m unittest tests.test_hook_source -v`; expect failure because the verifier does not exist.
- [ ] Locate the exact maintainable source and record immutable provenance. If this cannot be established, write the concrete evidence to the research document and stop without implementing later tasks.
- [ ] Implement the verifier and isolated build invocation without accessing installed game paths.
- [ ] Run targeted tests, then perform the isolated real x64 build and record architecture/exports/dependencies and output hash.
- [ ] Commit the feasibility evidence and verifier.

### Task 2: Protocol-v2 read-only snapshot contract

**Files:**
- Create or modify hook source for protocol-v2 snapshot capture.
- Create: `protocol/live-inventory-v2.schema.json`
- Modify: `bridge/DeckyBridgeController.cs`
- Modify: `backend/bridge.py`, `backend/models.py`, `backend/controller.py`
- Create: `tests/test_live_inventory_protocol.py`

**Interfaces:**
- Consumes: Task 1 verified hook build.
- Produces: `CapabilityManifest`, negotiated protocol session, `LiveSnapshot`, bounded protocol-v2 snapshot request/response, and `GdiaController.live_snapshot()`.

- [ ] Write failing tests for every required context/item field, schema and size bounds, session-scoped opaque IDs, capability manifest bounds, protocol negotiation, unsupported capability/build rejection, stale/replay rejection, and read-only no-mutation spies.
- [ ] Run targeted tests and observe missing protocol-v2 behavior.
- [ ] Implement minimal hook capture and relay on the game/UI thread with atomic private file IPC and a closed typed dispatcher for the approved capability allowlist.
- [ ] Run hook, Python, bridge-build, and full repository tests.
- [ ] Commit stage 1.

### Task 3: Conservative pet Cabalist classifier

**Files:**
- Create: `backend/selling_classifier.py`
- Create: `tests/fixtures/live_inventory/*.json`
- Create: `tests/test_selling_classifier.py`
- Modify: `backend/models.py`, `backend/controller.py`, `src/index.tsx`

**Interfaces:**
- Consumes: Task 2 immutable item descriptors.
- Produces: `classify_snapshot(snapshot, build_plan) -> SellingProposal` with `upgrade`, `keep`, `other-build`, `protected`, and `sell-candidate` plus reasons.

- [ ] Write failing golden tests for the pet Cabalist plan, every hard-protection category, the three named exceptions, unknown/missing descriptors, relevant skills/conversions/modifiers, and best/only-copy inputs.
- [ ] Run targeted tests and observe missing classifier behavior.
- [ ] Implement conservative classification and a read-only proposal UI.
- [ ] Prove classifier/build/protection policy reloads outside the hook without a game restart or hook rebuild.
- [ ] Fuzz malformed descriptors and run backend/UI/full tests.
- [ ] Commit stage 2.

### Task 4: Vendor dry-run and confirmation contract

**Files:**
- Create: `protocol/vendor-transaction-v2.schema.json`
- Modify hook source, `bridge/DeckyBridgeController.cs`, `backend/bridge.py`, `backend/models.py`, `backend/controller.py`, `src/index.tsx`
- Create: `tests/test_vendor_preflight.py`

**Interfaces:**
- Consumes: Task 3 proposal and Task 2 snapshot bindings.
- Produces: dry-run validation and a short-lived single-use `ConfirmationToken`; no sale operation in this task.

- [ ] Write failing tests for explicit confirmation, vendor/session/character/snapshot/generation bindings, item instance/fingerprint/location/stack bindings, expiry, replay, modal/combat/save/transfer state, and zero vendor mutations.
- [ ] Implement dry-run validation, proposal review UI, and token issuance.
- [ ] Run protocol, backend, UI, hook, fuzz, and full tests.
- [ ] Commit stage 3.

### Task 5: Confirmed per-item selling and audit

**Files:**
- Modify hook source and protocol, bridge/backend/controller/UI files from Task 4.
- Create: `backend/selling_audit.py`
- Create: `tests/test_confirmed_selling.py`

**Interfaces:**
- Consumes: Task 4 token and exact proposal.
- Produces: idempotent `commit_sale(token) -> BatchSaleResult`, append-only audit, and resnapshot/reconcile behavior.

- [ ] Write failing tests for exact per-item revalidation, moved/changed/protected items, vendor close, partial success, timeout/uncertainty, idempotency, no automatic retry, and append-only audit.
- [ ] Implement the smallest allowlisted game-thread sale operation and one explicit overlay confirmation.
- [ ] Run all hook, protocol, backend, UI, fuzz, and repository tests.
- [ ] Commit stage 4.

### Task 6: Conditional buyback and favorites

**Files:**
- Modify protocol, hook, backend, controller, and UI files.
- Create: `tests/test_buyback_favorites.py`

**Interfaces:**
- Consumes: Task 5 audit and live vendor snapshot.
- Produces: same-session exact-fingerprint buyback offers and persistent local favorites.

- [ ] Write failing tests for same-vendor/session/fingerprint and iron checks, unavailable undo messaging, favorite protection, and stale-session rejection.
- [ ] Implement conditional buyback assistance and local favorite persistence.
- [ ] Run all suites and commit stage 5; do not add autonomous selling.

## Final verification

- [ ] Whole-branch review for protocol security, mutation correctness, conservative classification, and no active-installation paths.
- [ ] Verify no repository test/build command accessed Steam or compatdata.
- [ ] After explicit permission that gameplay ended, deploy only to a disposable backed-up test character and perform staged live validation; otherwise stop before deployment.
