# Native Reagent Deposit Hot Module Design

## Goal

Prove the resident live-integration dispatcher can acquire a new game-specific mutation without rebuilding or restarting the resident hook by hot-loading a module that invokes Grim Dawn v1.3.0.0's own player-inventory “Deposit Reagents” operation.

## Exact-build native contract

The qualified x64 `Game.dll` exports `GAME::PlayerInventoryCtrl::DepositReagents()` as `?DepositReagents@PlayerInventoryCtrl@GAME@@QEAAXXZ` at RVA `0x3f42a0`. Its exact-build disassembly iterates the inventory-controller sack vector at offsets `+0x20..+0x28`, calls `GAME::InventorySack::DepositSackIntoReagents(GAME::ControllerPlayer*)` for each sack using the controller pointer at `+0x10`, and calls `GAME::GameEngine::SaveReagents()` when any sack reports a move.

The already-qualified inventory layout reads the same sack vector at `Player + 0x4820`; therefore the embedded `PlayerInventoryCtrl` begins at `Player + 0x4800`. The hot module must derive this pointer only after validating the controller's exact-build structure: its owner pointer is non-null, its sack vector is ordered, contains no more than eight entries, and every present sack pointer is non-null.

## Command

Add `inventory.deposit_reagents` to the reloadable inventory-actions module. It accepts exactly the two-byte empty JSON object `{}`, rejects whitespace variants, malformed input, objects with fields, and oversized payloads, rejects unavailable/invalid live objects or unresolved exports, and invokes the exported top-level operation exactly once. The resident dispatcher already executes module commands synchronously on the qualified game update thread; no resident changes or restart are required.

Success means the native call returned without a structured exception and the command returns `{"invoked":true}`. A primitive-only `InvokeDepositSafely` helper owns the `__try/__except` boundary so the MSVC `/EHsc` build does not mix SEH with C++ objects requiring unwinding. The native method returns `void`, so item movement is established end-to-end by taking a fresh `inventory.snapshot` immediately before the command and another immediately after it, then comparing stable item fingerprints and stack counts. No stash window is opened and no per-item cursor operation is used.

## Safety and lifecycle

- Keep the currently running game process and resident hook alive.
- Build and test the module independently before hot-loading it.
- Preserve exact-build qualification and fail closed on unexpected object layout.
- Refresh the verified save backup before the live mutation if progress changed.
- Unload the prior inventory-actions module, load the new checksum-pinned and revision-bumped DLL, take a fresh before snapshot, confirm it contains at least one Component or Crafting Material candidate, invoke once, and take a fresh after snapshot.
- Do not use the old quick-drop mutation scripts.

## Verification

Portable tests exercise controller validation and prove invalid, oversized, empty-owner, excessive-sack, and null-sack layouts fail closed without invoking a native callback. A Windows module test supplies a real ABI host with controlled pointers and export resolution, invokes `inventory.deposit_reagents`, and asserts exactly one native callback plus the success response. Source-preparation tests prove the new portable header reaches the isolated Windows build tree. Existing tests and CI remain green. The live proof reports which inventory records and stack quantities disappeared or decreased after the native action; a snapshot with no candidate or no delta is reported as an incomplete end-to-end proof, never as success.
