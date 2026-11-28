# Native Reagent Deposit Hot Module Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add and live-prove a reloadable `inventory.deposit_reagents` command that invokes Grim Dawn v1.3.0.0's native inventory deposit operation without rebuilding or restarting the resident hook.

**Architecture:** Put exact-build `PlayerInventoryCtrl` pointer derivation and structural validation in a small portable header. The existing hot module resolves and invokes the game's exported top-level `DepositReagents()` method on the resident update thread, while fresh snapshots establish the before/after effect.

**Tech Stack:** C++14, Windows x64 DLL ABI, Python unittest build harness, GitHub Actions, existing live-integration protocol v2.

**Spec:** `docs/superpowers/specs/2026-11-28-native-reagent-deposit-hot-module-design.md`

## Global Constraints

- Do not restart or relaunch the current Grim Dawn session.
- Do not modify the resident hook ABI or kernel.
- Invoke `GAME::PlayerInventoryCtrl::DepositReagents()` exactly once through its exported symbol.
- Fail closed unless the exact-build controller layout validates.
- Do not open the stash or use per-item cursor/quick-drop operations.
- Refresh the save backup before mutation if game progress changed.

## Review Focus

- A stale or null player must reject without native invocation.
- A corrupt controller sack vector must reject without native invocation.
- A missing exact-build export must reject without native invocation.
- A malformed or non-empty payload must reject without native invocation.
- A successful command must invoke the native operation exactly once and return bounded JSON.

---

### Task 1: Exact-build controller validation

**Files:**
- Create: `hook/live/LiveReagentDepositCore.h`
- Create: `tests/native_reagent_deposit_test.cpp`
- Create: `tests/test_native_reagent_deposit.py`
- Modify: `scripts/prepare-live-hook.py`
- Modify: `tests/test_live_overlay.py`

**Interfaces:**
- Consumes: an abstract safe-memory reader and a `Player*` address.
- Produces: `bool ResolveReagentDepositController(ReagentDepositMemory&, std::uintptr_t player, std::uintptr_t& controller)`.

- [ ] **Step 1: Write the failing native test**

Cover the valid `Player + 0x4800` layout and null player, null owner, reversed vector, more than eight sacks, and null sack-pointer cases. Assert failures leave the output controller zero.

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m unittest tests.test_native_reagent_deposit -v`
Expected: FAIL because `LiveReagentDepositCore.h` is absent.

- [ ] **Step 3: Implement the validator**

Create `ReagentDepositMemory::Read(address, out, size)` and `ResolveReagentDepositController(...)`. Validate owner `+0x10`, vector `+0x20/+0x28/+0x30`, a maximum of eight pointers, and each sack pointer. Copy the header into the isolated hook tree for inventory-pump builds and test the copy.

- [ ] **Step 4: Run test to verify it passes**

Run: `python -m unittest tests.test_native_reagent_deposit -v`
Expected: PASS.

- [ ] **Step 5: Commit**

Commit message: `feat: validate native reagent deposit controller`

### Task 2: Reloadable native deposit action

**Files:**
- Modify: `hook/modules/InventoryActions.cpp`
- Create: `tests/windows_inventory_actions_test.cpp`
- Modify: `scripts/build-hook-source.ps1`
- Modify: `tests/test_hook_source.py`

**Interfaces:**
- Consumes: `ResolveReagentDepositController(...)`, `GdiaActionHostV1::player`, and `resolveExport`.
- Produces: module action `inventory.deposit_reagents` returning `{"invoked":true}` after one successful native call.

- [ ] **Step 1: Write failing module and source-preparation tests**

The Windows test loads the module entry point with a controlled real ABI host, locates the action, verifies malformed payload, whitespace-only variants, objects with fields, missing export, and invalid layout reject without invocation, then verifies the exact payload `{}` invokes exactly once and returns the literal success JSON. The source test asserts the Windows build runs this executable.

- [ ] **Step 2: Run tests to verify they fail**

Run: `python -m unittest tests.test_hook_source tests.test_native_reagent_deposit -v`
Expected: FAIL because the module action and Windows test build are absent.

- [ ] **Step 3: Implement `DepositReagents` and include it in the module action table**

Resolve `?DepositReagents@PlayerInventoryCtrl@GAME@@QEAAXXZ`, validate the live controller, call it through a primitive-only `InvokeDepositSafely(void*, function_pointer)` SEH helper, return the bounded literal response only after the call completes, and bump the module revision to `module-v19`.

- [ ] **Step 4: Add the Windows module test to the pinned build**

Compile and run `windows_inventory_actions_test.cpp` with `InventoryActions.cpp` before building the DLL.

- [ ] **Step 5: Run focused and full tests**

Run: `python -m unittest tests.test_hook_source tests.test_native_reagent_deposit -v`
Expected: PASS.

Run: `python -m unittest discover -s tests -v`
Expected: PASS.

- [ ] **Step 6: Commit**

Commit message: `feat: hot-load native reagent deposit action`

### Task 3: Build, review, and live proof

**Files:**
- Modify: `docs/live-inventory-runtime-test.md`
- Runtime artifact: private integration module directory only.

**Interfaces:**
- Consumes: checksum-pinned module artifact and existing module load/unload/snapshot command transport.
- Produces: recorded artifact hash, fresh before/after snapshots, one native invocation result, and a movement delta.

- [ ] **Step 1: Dispatch the pinned Windows build and verify its tests and artifact**

Expected: workflow green and a PE x64 inventory-actions DLL with the expected exported module entry point.

- [ ] **Step 2: Obtain a fresh whole-branch review and resolve Important/Critical findings**

Expected: no unresolved Important or Critical finding.

- [ ] **Step 3: Refresh backup if needed, hot-swap the module, and capture a fresh before snapshot**

Expected: backup verification succeeds; old module unload and checksum-pinned v19 load succeed without restart; snapshot belongs to the current session/generation/character and contains at least one Component or Crafting Material candidate.

- [ ] **Step 4: Invoke once**

Expected: `inventory.deposit_reagents` returns `{"invoked":true}`.

- [ ] **Step 5: Capture after snapshot and report delta**

Expected: Components/Crafting Materials have disappeared or decreased while unrelated inventory entries remain. If no candidate exists or no delta occurs, report the end-to-end proof as incomplete and do not claim success.

- [ ] **Step 6: Document and commit the runtime evidence**

Commit message: `docs: record native reagent deposit proof`
