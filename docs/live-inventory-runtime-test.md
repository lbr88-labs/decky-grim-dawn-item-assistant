# Controlled inventory runtime test candidate

This candidate has not passed a live runtime test. Do not install it while the
current game session is active. The ZIP is a candidate, not an automatic update.

After explicit permission to end gameplay, close the game and Item Assistant.
Use a disposable character backed up outside Steam/compatdata. Before replacing
anything, copy the current hook, IAGrim.dll, bridge/config and their SHA-256 hashes
to a uniquely named backup outside the installation. Record the exact paths.
Never overwrite the backup or user data.

Verify every candidate file against candidate.json, the installed Game.dll and
Engine.dll against the exact hashes there, and the MSVC runtime prerequisites
against dependencyClosure. The candidate deliberately contains no game binaries
or runtime-library replacements. A missing or different dependency stops this
test until its compatibility has been qualified. Keep original IA dependencies
and their assembly versions. Prepare owner-only 0700 integration-v2 directories
and verify response files remain 0600 under Proton; Windows owner ACLs alone are
not sufficient evidence of the Unix modes. Do not weaken the Python checks.

Configure both future IA/game launches with GDIA_LIVE_CONTEXT_PROBE=1. Configure
the game's GDIA_LIVE_INTEGRATION_ROOT to the Windows path for the same IA
deckybridge/integration-v2 directory used by the relay. This opt-in must be
removed after the test. Do not attach a second hook to an already running game.

Start IA and the game through the existing supported launch/injection path.
First call the external IntegrationService discovery/negotiation endpoints.
Only context and inventory may be available. Confirm gameBuild and hookBuild
match candidate.json and schema hashes match the packaged backend. Read context
through menu/load/world/menu, observing fresh timestamps and generation changes.
Inventory outside a playable world must return not_ready.

In the disposable world, request an inventory snapshot through the Python
service and compare item records, stacks, bag numbers and pixel anchors to the
actual visible bags. All descriptors are incomplete with unknown protection
metadata; policy must keep them protected. No mutations are enabled. Subscribe
to one domain, move an item manually, and verify sequence progression. Pause
polling until overflow, require resync, then verify a new snapshot restores the
stream. Reconnect and verify subscriptions/cache reset. Character/world changes
must change generation and item IDs. Test a wrong-build fixture offline only.

Stop the game and IA, restore the exact backed-up files/config, remove opt-in
variables, verify restored hashes, and confirm ordinary launch works. Preserve
pointer-free snapshots and results as runtime evidence. Any crash, stale state,
permission mismatch, unexpected write or missing item stops qualification;
record it and restore before continuing. Do not use a valuable character for
this test or infer selling safety from read-only results.
