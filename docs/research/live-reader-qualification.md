# Live-reader qualification evidence

Date: 2026-11-27. **Exact target binaries statically identified; context reader
candidate implemented, pending Windows CI and controlled runtime qualification.**

The production C# relay still advertises unavailable capabilities. The native
file pump does not call the reader yet. Actual Deck telemetry is not available.

## Provenance and source paths

The clean isolated official IA checkout at `/tmp/live-inventory-hook-source-iagd`
is at `f677830c7c46115f66846dcc829dc322f523c427`, tag `1.5.9816.11710`.
Its locally fetched origin/master is the same commit, without claiming the
remote cannot have moved since acquisition.

| File under HookDll/Hook | Git blob |
| --- | --- |
| GrimTypes.h | `07cf105b45dc8e668b6b2f0b8d8d43c87337f613` |
| GrimTypes.cpp | `ec7abccb0c745bcfabb608b57192004b52457c64` |
| InventorySack_AddItem.cpp | `b08b13513ab0b085a4ca7799b0fb3b6b25d792d7` |
| GameEngineUpdate.cpp | `41191daf3ef53c3917b50e7252b6c956f80953e6` |
| GetPrivateStash.cpp | `9669a222c5cc9d6b000ba565ef160ba4faa17660` |
| Exports.h | `b9327917c0db5df933d09d4a1aaa66f24dbcb56d` |

`InventorySack_AddItem.cpp:93` and `:732` establish the existing game-thread
Update detour. `GrimTypes.cpp:184` implements a world-alive predicate using
loading, online and main-player getters. `GrimTypes.cpp:149` resolves the exported
engine pointer slot. The separate GameEngineUpdate debug hook is disabled;
the candidate integrates the existing detour instead of adding a competing one.

The already extracted official IA hook SHA-256 is
`96131c8b65d14890e80f786dea5a5ba2640089ccb8ba7c3fb87b5651d461d5b1`.
Its string table contains the context symbols below. That establishes the
shipped hook requests those names; it does not establish a target game ABI.
The phase-zero rebuilt hook SHA-256 is
`55f743a43e99f7d36db91f47228792469a6d08033fa50de09b35a3930fc1b2e5`.
Neither hook was executed during this investigation.

## Target game identity

After the original isolated artifacts proved insufficient, explicit authorization
permitted read-only static inspection of installed game binaries and their Steam
manifest. No binary was executed, copied into an installation, or uploaded.
`appmanifest_219990.acf` identifies app **219990**, build **26655545**, branch
**playtest**, base depot 219991 manifest **8464398994049966088**. Account identifiers
and the raw Steam manifest are intentionally omitted from repository evidence.

Files were read under `/home/deck/.local/share/Steam/steamapps/common/Grim Dawn/x64/`:

| File | SHA-256 | COFF timestamp | Image size | Exports |
| --- | --- | --- | --- | --- |
| Game.dll | `4e259d4f44d11b25086a975881f2a02c16b76c079a4cb3a3496b69b3bc7aa6f3` | `0x6af774a6` | `0xae5000` | 25116 |
| Engine.dll | `b0881e4e2f7bc689871cca2310adb589b35731972412561fe59d05b1cf20b63c` | `0x6af7742e` | `0x450000` | 6286 |
| Grim Dawn.exe | `c087e4697ede43783ac8c4df46f167fccfd0fbcef46c7e3602fe0bbad9893f20` | `0x6af77535` | `0x485000` | 26 |

All are AMD64 PE32+, image version 0.0, with no delay imports. Game.dll imports
Engine.dll, kernel32/user32/shell32/ole32/winmm, lua51 and MSVC/CRT DLLs.
Engine.dll additionally imports advapi32, gdi32, iphlpapi, psapi, ws2_32,
steam_api64, freeimage and zlibwapi. The EXE imports Game.dll, Engine.dll,
crashreport/statreport, wininet and those OS/runtime families. The existing PE
parser and `objdump -p` inspected headers/imports/exports; `objdump -d -M intel`
inspected selected functions. COFF timestamps are distinct from the export
directory timestamps; the native gate uses the COFF values above.

## First reader: world context

| Purpose | Exact Game.dll export | RVA |
| --- | --- | --- |
| Update seam | `?Update@GameEngine@GAME@@QEAAXH@Z` | `0x2d4d60` |
| Engine slot | `?gGameEngine@GAME@@3PEAVGameEngine@1@EA` | `0xa65288` |
| Loading | `?IsGameLoading@GameEngine@GAME@@QEBA_NXZ` | `0x2c2b30` |
| Online | `?IsGameEngineOnline@GameEngine@GAME@@QEBA_NXZ` | `0x2f6110` |
| Main player | `?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ` | `0x2eb420` |

Loading consists of `0f b6 81 48 6d 03 00 c3`, a byte read at engine+0x36d48.
That differs from the retail source comment's +0x36d10. Online consists of
`0f b6 41 34 c3`, a byte read at engine+0x34. GetMainPlayer is a bounded
130-byte routine: obtain local player ID, resolve through the object manager,
check null/type and return. It calls Engine.dll's singleton accessor; therefore
Engine.dll is independently hash gated. Loading/online flags alone do not prove
a world remains alive; the player result is required.

The native adapter hashes the exact on-disk Game.dll and Engine.dll files on IA's
existing worker, after loader lock releases. It validates loaded PE headers,
exact RVAs and executable-page getter signatures before enabling observation.
Entire loading/online implementations and the first 28 GetMainPlayer bytes are
checked in loaded memory, in addition to full-file identity. Update's prologue
is already detoured by IA, so its loaded bytes are not compared to the original
file prologue. Its RVA and the full-file identity still gate the seam.

Observation runs only on the existing Update thread, at most every 250ms. A
primitive-only SEH boundary invalidates failed reads. Null/loading/offline/no
player produce unloaded context. Player/world transitions invalidate generation;
internal player keys never leave the tracker. Session IDs come from CoCreateGuid,
not pointers. Closed dispatch rejects other threads; cached observations expire
after 2000ms. Unknown mod/hardcore values are nullable in the wire schema, whose
hash changes accordingly; native hashes are generated from canonical schemas.

## Inventory, equipment and vendor next targets

The pinned hook has shared transfer/private stash access and AddItem events.
Those do not enumerate current bags: preexisting, removed, moved and equipped
items are not reconstructed. `GetItemReplicaInfo` at InventorySack_AddItem.cpp:564
requires an already known item object. GrimTypes.h:62/72 explicitly warns that
the retail FOA replica layout must be verified against target Game.dll; a wrong
layout overwrites memory. An ItemEquipment tooltip method does not prove an
equipped location. Transfer stash open state does not prove vendor state.

The inspected target exports reveal concrete next research paths:

| Target | RVA | Static evidence / remaining question |
| --- | --- | --- |
| Character::GetInventoryItems | `0x63b80` | returns vector reference at +0xd88; mem::vector layout and ID resolution need qualification |
| Character::GetInventory | `0x63eb0` | returns object at +0xd80 |
| Character::GetInventoryReplica | `0x63ba0` | writes replica collection; output ABI needs qualification |
| Player::GetSack | `0x3d8570` | indexes pointer table at +0x4820 without bounds checking; valid sack count required |
| InventorySack::GetInventory | `0x8ef90` | returns map reference at +0x20; bounded traversal/layout unproven |
| ControllerCharacter::GetEquipmentCtrl | `0x12c180` | returns +0xd0; current-player controller path/slot enumeration unproven |
| GameEngine::GetTradeManager | `0x2d4420` | returns pointer at +0xe0; NPC vendor semantics unproven |
| TradeManager::GetTradePartner | `0x584590` | returns ID at +0x114; player trade cannot be assumed equivalent to NPC vendor |

These are research targets, not available capabilities. No generic memory
read/write API or policy is introduced.

## Candidate build and runtime preparation

`build-hook-source.ps1 -LiveContextReader` adds the reader only to the isolated
build copy. Windows CI compiles/runs an adapter test proving absent Game.dll fails
closed, builds the x64 candidate and inspects its PE/dependency closure. Candidate
observation requires explicit target-process `GDIA_LIVE_CONTEXT_PROBE=1`.
All production C# capabilities remain unavailable because no operational native
file pump forwards game-thread requests to `LiveContextDispatch` yet.

Before runtime use: complete that bounded pump/relay, cross-language lifecycle
tests, and an immutable candidate package with manifest, hashes and dependency
closure. Deployment waits for explicit permission to end the active session.
Back up the known-good hook/relay/config outside the installation, use a backed-up
disposable character, and first verify actual fresh context across
menu/load/world/menu. Restore the original package and verify its hashes.
Inventory needs independent traversal/layout qualification before activation.
No selling or mutation belongs in this runtime test.

No installation writes, process attachment/memory reads, injection or deployment
occurred. Initial Steam file discovery listed matching filenames under compatdata
before searches were restricted to the exact installed x64 directory; no
compatdata file content was read or changed.
