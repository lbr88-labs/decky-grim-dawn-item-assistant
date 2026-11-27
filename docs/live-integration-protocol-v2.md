# Read-only integration protocol v2

This branch contains the protocol foundation and synthetic lifecycle proof.
**No live game domain is qualified or advertised as available.** The current
production allowlists are empty. No hook transport is connected, no game-thread
adapter is enabled, and the C# discovery skeleton is not wired into Item
Assistant's transfer timer. Real domain readers require researched game symbols,
ABI/build checks, a bounded off-thread file pump, and a qualified game-thread seam.
Do not treat synthetic fixture data as live telemetry.

## Contracts and consumers

`backend/integration_protocol.py` is the canonical closed schema definition.
Schema IDs are SHA-256 of its sorted compact JSON definitions. Object keys are
exact, integers reject booleans, floating values must be finite and bounded,
collections and strings have fixed maxima, and identities are nonzero canonical
UUIDs. Character, context, equipment, inventory, and vendor definitions include
unknown values explicitly. Inventory descriptors retain completeness and unknown
protection flags so an external policy can protect incomplete data.

`IntegrationService` performs discovery, checks exact known builds and schema
hashes, negotiates session/protocol, and consumes only closed read verbs:
`snapshot`, `subscribe`, `poll`, `resync`. It owns a fresh snapshot cache and
invalidates it after overflow, missing/out-of-order sequence, character/generation
change, malformed events, or reconnect. Explicit reads/resync restore the cache;
later queued events cannot erase an overflow barrier. Returns are deep copies.
Unknown domains are rejected before transport, including every mutation verb.
The existing Item Assistant stash-transfer bridge remains separate.

Every request has protocol 2, a fresh UUID request ID, creation time in Unix
milliseconds, and an allowlisted verb. Negotiated requests also carry the session
ID and their typed fields. Responses echo protocol/request ID with exactly one
of `result` or `{ "error": { "code": "..." } }`. Limits cap bytes at 65536,
inventory entries at 256, subscriptions at 4, queued events at 8, publish rate at
one per 250 ms, and snapshot freshness at 2000 ms. A manifest may tighten limits.
Snapshots bind hook/game build, session, character, snapshot UUID, generation,
sequence, domain and capture time. Unknown builds/schemas fail closed.

`PrivateFileTransport` is lazy and uses `<bridge>/integration-v2/requests` and
`responses`, owner-only directories/files, atomic request rename, UUID filenames,
bounded regular-file reads, symlink rejection, duplicate-JSON-key rejection, and
bounded timeout/cleanup. It never starts a process. The future server must use
the same owner-only atomic publication contract and enforce request age/replay.
Calling a plugin read endpoint currently cannot obtain live telemetry because
there is no attached qualified server.

## Native and relay seams

`hook/live/LiveIntegrationCore.h` is a portable typed read-only dispatcher with
closed enums, build/schema/session negotiation, request age/replay rejection,
context-reader injection, sequence/generation, bounded event queue, overflow pause
and explicit resync. Its synthetic reader supplies only a world-loaded boolean;
it does not implement the other domain readers. The core currently has one
context subscription, within the wire manifest's maximum of four. Its bounded
replay ledger refuses further requests after 64 requests, requiring a new core
with a new session. A production adapter must reconcile these actual limits in
its manifest and session lifecycle before activation.

`LiveIntegrationOverlay.cpp` is dormant. `build-hook-source.ps1
-LiveIntegrationOverlay` copies the core into the isolated verified upstream
build copy and adds its translation unit with precompiled headers disabled. It
does not patch dllmain or enable a detour. The original phase-zero build remains
unchanged without that explicit switch.

`bridge/LiveIntegrationRelay.cs` is a bounded discovery skeleton. It advertises
all five domains as unavailable and rejects other verbs. There is no native
forwarding or game reference. Its replay ledger likewise stops at 64 discoveries.
The C# contract test checks its actual emitted manifest against the Python schema
hashes to prevent drift. This class is intentionally not copied into the active
Item Assistant build until an actual qualified native relay is available.

## Verification and remaining gates

Run `python3 -m unittest discover -v`. Portable native assertions compile with
g++/C++14 when its standard headers are available; explicit environment variable
`GDIA_NATIVE_TEST_CXXFLAGS` can provide a valid alternate header/toolchain path.
Missing compiler/headers are reported as skips. C# assertions and cross-language
manifest checks require .NET 10; `live-protocol.yml` runs them and a Windows x64
overlay source build in isolation. These CI gates do not execute the resulting
DLL or qualify it for a game session.

Before live telemetry can be enabled: research and implement all required safe
domain readers and exact build detection; prove game-thread capture and bounded
file pump/relay operation; complete cross-language lifecycle integration tests;
qualify MSVC runtime dependencies; obtain explicit end-of-session authorization;
and validate against a backed-up disposable character. Policy and mutation tasks
can use fixtures but must not assume those live-read gates have passed.
