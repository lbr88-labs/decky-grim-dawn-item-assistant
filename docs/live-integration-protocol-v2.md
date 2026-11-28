# Read-only integration protocol v2

This branch contains the protocol foundation plus an opt-in context/inventory
reader and operational native/C# pump for Steam playtest build 26655545. Exact
Game/Engine hashes, layouts and signatures are recorded in the research document.
Windows compilation and controlled runtime validation must pass before readiness
can be claimed. No actual Deck state has yet been observed through this service.
The default unconnected C# discovery object still reports unavailable domains.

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
bounded timeout/cleanup. It never starts a process. The opt-in relay forwards
only the six closed read verbs into a fixed 472-byte native packet. The native
worker performs filesystem I/O; the existing game Update thread drains at most
two requests/frame from an eight-entry queue. `GDIA_LIVE_CONTEXT_PROBE=1` and the
exact shared private `GDIA_LIVE_INTEGRATION_ROOT` enable a future runtime test.
Backend allowlists accept only `live-v2-reader-1` and
`steam-219990-playtest-26655545`; the hook independently gates module hashes and
signatures before discovery. Windows owner ACLs and actual Proton Unix modes
must both pass runtime verification.

Inventory reads return `{pageIndex,pageCount,snapshot}` with 16 items/page and
at most 16 pages. First requests have the ordinary snapshot/resync shape;
continuations add exact `snapshotId` UUID and `pageIndex` in 1..15. Every page
binds identical session/character/generation/sequence/capture time/snapshot ID.
The native core requires the next page and retains a bounded copy for 2000ms.
The service commits only complete validated reassembly; errors discard the old
inventory cache and require resync. Pages obey 64 KiB individually; the local
aggregate cache can hold 256 items. Missing/replayed/order-changed pages fail
closed. No item is silently truncated.

## Native and relay seams

`hook/live/LiveIntegrationCore.h` is a portable typed read-only dispatcher with
closed enums, build/schema/session negotiation, request age/replay rejection,
context-reader injection, sequence/generation, bounded event queue, overflow pause
and explicit resync. Its native adapter supplies world context and bounded
inventory; unproven fields remain unknown/incomplete. One subscription is
supported and advertised. Changed inventories larger than one page signal
overflow and require paginated resync. Unchanged large inventories emit no
oversized events; cache freshness still expires normally. Replay storage retains
at most 64 still-valid requests and retires only TTL-expired entries. Negotiation
resets subscriptions and queues for reconnect.

`LiveIntegrationOverlay.cpp` is dormant. `build-hook-source.ps1
-LiveIntegrationOverlay` copies the core into the isolated verified upstream
build copy and adds its translation unit with precompiled headers disabled. It
does not patch dllmain or enable a detour. The original phase-zero build remains
unchanged without that explicit switch.

`build-hook-source.ps1 -LiveInventoryPump` opts into the qualified reader and
operational worker seam in an isolated source copy. It creates no additional
detour or worker thread. The C# file server is copied into the candidate IA build
and starts off its UI thread only with the opt-in variable. Its strict JSON
validation, TTL/replay handling and fixed packet constrain native dispatch.
Equipment, character details, vendor and all mutations remain unavailable.

## Verification and remaining gates

Run `python3 -m unittest discover -v`. Portable native assertions compile with
g++/C++14 when its standard headers are available; explicit environment variable
`GDIA_NATIVE_TEST_CXXFLAGS` can provide a valid alternate header/toolchain path.
Missing compiler/headers are reported as skips. C# assertions and cross-language
manifest checks require .NET 10; `live-protocol.yml` runs them and a Windows x64
overlay source build in isolation. These CI gates do not execute the resulting
DLL or qualify it for a game session.

Before runtime use, Windows compile/smoke/build/PE inspection, runtime dependency
qualification and independent review must pass. The workflow packages both changed
DLLs, immutable hashes, prerequisites and a reversible test procedure in a
candidate ZIP. It performs no deployment. Obtain explicit end-of-session
permission and validate on a backed-up disposable character using
`docs/live-inventory-runtime-test.md`. Fixture results are not live evidence.
