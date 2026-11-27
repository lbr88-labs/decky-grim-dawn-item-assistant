# Item Assistant hook-source feasibility

Date: 2026-11-27. **PASSED: exact pinned source located and an isolated AMD64
native build verified in Windows CI run 46053517873.**

The final outcome section at the end supersedes the historical local-only
blocker and intermediate pending findings preserved below. This is a source
build feasibility result, not approval to deploy or validation in the game.

Later tasks may consume this investigation only as proof that the pinned hook
source can be rebuilt and inspected as an AMD64 DLL; it is not runtime or
deployment qualification. No hook was loaded, injected, deployed, or executed. Steam,
compatdata, installed files, running processes, and the active game were not
accessed. All upstream acquisition and build attempts used `/tmp`.

## Immutable source provenance

The maintained source is [marius00/iagd](https://github.com/marius00/iagd),
matching `bridge/upstream.json`. Its lightweight tag `1.5.9816.11710` points
directly to commit `f677830c7c46115f66846dcc829dc322f523c427`.
The checkout's `origin` is `https://github.com/marius00/iagd.git`; `git status
--short` was empty immediately after checkout.

The actual hook is native **C++**, with a Visual C++ DLL project, rather than a
C#/.NET hook. Exact source references:

| Input | Pinned source / Git object |
| --- | --- |
| Hook source tree | [HookDll at pinned commit](https://github.com/marius00/iagd/tree/f677830c7c46115f66846dcc829dc322f523c427/HookDll), tree `f928452b3ebebfa87649b8df06b7d3471d6c80b1` |
| Hook project | [Custom.vcxproj](https://github.com/marius00/iagd/blob/f677830c7c46115f66846dcc829dc322f523c427/HookDll/Hook/Custom.vcxproj), blob `187ca2b33a20a6d7c7242f216e5ee3a6a9c9c0f2` |
| Hook solution | [GDIAHook.sln](https://github.com/marius00/iagd/blob/f677830c7c46115f66846dcc829dc322f523c427/HookDll/Hook/GDIAHook.sln), blob `919755669c1c09853c8888640f1464aa2074b9af` |
| Upstream instructions | [HookDll/README.md](https://github.com/marius00/iagd/blob/f677830c7c46115f66846dcc829dc322f523c427/HookDll/README.md), blob `3da12c3c2606ea5b95727184e3990323e2b5fcec` |
| Project license | [MIT, copyright 2019 marius00](https://github.com/marius00/iagd/blob/f677830c7c46115f66846dcc829dc322f523c427/LICENSE), blob `e79fabcb499fa796bcba59b46a169c7c1677ba4f` |
| Detours source | `HookDll/Detours-master/src`, tree `63282c03552e5d7d2a9910a46c073042385c76d9`; `detver.h` identifies version 4.0.1 |
| Detours license | [Microsoft MIT license](https://github.com/marius00/iagd/blob/f677830c7c46115f66846dcc829dc322f523c427/HookDll/Detours-master/LICENSE.md) |

The most recent commit touching `HookDll` at this pin is
`80c42508e314963d20537e1d8d3da294b09dca08` ("Now calls GetModName() less
aggressively"). This is evidence of the source lineage, not proof that a
particular release DLL was built from those exact inputs. The pinned checkout
does not track an `ItemAssistantHook*.dll` or a `.github/workflows/*` build recipe.
No source or binaries were vendored into this project.

## Project and dependency findings

`HookDll/Hook/Custom.vcxproj` has `Release|x64`,
`ConfigurationType=DynamicLibrary`, `PlatformToolset=v140`, Unicode,
`WindowsTargetPlatformVersion=10.0.26100.0`, and
`TargetName=ItemAssistantHook_x64`. Its linker explicitly writes
`$(OutDir)ItemAssistantHook_x64.dll` and links `detours.lib`; the runtime is
`MultiThreadedDLL` (`/MD`). The hook source includes `windows.h`, `atlbase.h`, and
Boost filesystem/thread/property-tree headers.

The README lists Visual Studio, v140, Boost x64, and SDK 10.0.22000.0 or newer.
Its Boost prerequisite says 1.64, while its compilation section links 1.78.0.
The project uses `$(BOOST)` plus developer-specific absolute Boost, ATL, and
older SDK paths. These inputs need explicit versioning and isolation before a
reproducible build can be claimed. The project imports user property sheets,
another input that a future isolated recipe must control.

Upstream includes a **prebuilt** Detours `x64/detours.lib` (Git blob
`cadd3caa0b4ff6c59d8a431dd7ee201604fb56cb`, SHA-256
`f9834ce0e7fe44c96067082ce797e0809c5af3d4af35cc33c038a09c52f7712d`).
A source rebuild must regenerate Detours and bind the hook to that rebuilt
library rather than treating this binary as source provenance.

The adjacent `CMakeLists.txt` is not a demonstrated alternative: it declares
`add_executable(Hook ...)`, lists source files absent from this pinned tree
(including `CanUseDismantle.cpp`), and wraps the prebuilt Detours `.lib`. It
cannot be accepted as a verified x64 DLL build recipe. `Exports.h` contains
decorated **game** symbol names used by the hook; these must not be mistaken
for verified exports of the hook DLL.

## Isolated acquisition and attempted builds

The first sandboxed network probe failed DNS resolution. A permitted network
clone then succeeded, with all checkout data under `/tmp`:

```bash
git clone --no-checkout https://github.com/marius00/iagd.git /tmp/live-inventory-hook-source-iagd
cd /tmp/live-inventory-hook-source-iagd
git checkout --detach f677830c7c46115f66846dcc829dc322f523c427
git rev-parse HEAD
git tag --points-at HEAD
```

Results: exit 0; HEAD is the exact pinned commit; tag output is
`1.5.9816.11710`. No installer was downloaded or run.

Attempted from `/tmp/live-inventory-hook-source-iagd`:

```bash
msbuild HookDll/Hook/Custom.vcxproj -t:Rebuild -p:Configuration=Release -p:Platform=x64 -p:OutDir=/tmp/live-inventory-hook-build/out/ -p:IntDir=/tmp/live-inventory-hook-build/obj/
```

Exit **127**: `/bin/bash: line 1: msbuild: command not found`.
This command records an attempted build, not a validated Windows path recipe.

Attempted from `/tmp/live-inventory-hook-source-iagd/HookDll/Detours-master/src`:

```bash
nmake /nologo DETOURS_TARGET_PROCESSOR=X64
```

Exit **127**: `/bin/bash: line 1: nmake: command not found`.

`shutil.which` returned no executable for `msbuild`, `MSBuild.exe`, `cl`,
`cl.exe`, `nmake`, `nmake.exe`, `cmake`, `clang`, `clang-cl`, `lld-link`,
`x86_64-w64-mingw32-g++`, `wine`, or `dotnet`. `objdump` is available at
`/usr/bin/objdump`, but inspection tooling cannot replace a compiler or prove
buildability. No toolchain was installed and no existing Wine prefix was used.

## TDD RED evidence and stopping point

Before investigating the cloned source, a temporary `tests/test_hook_source.py`
defined two fixture-backed behavioral contracts:

- `test_missing_project_is_rejected_even_with_named_binary`: a temporary source
  directory contains only `ItemAssistantHook_x64.dll` with bytes `MZ\x00\x00`.
- `test_unrelated_project_cannot_satisfy_hook_source_gate`: a temporary directory
  contains `Unrelated.csproj` with `AssemblyName=ItemAssistantHook_x64` and
  `TargetFramework=net10.0-windows`.

Each test required `scripts/verify-hook-source.sh` to exist, then intended to
invoke `bash VERIFIER SOURCE OUTPUT`, require nonzero exit, and require a
project-rejection diagnostic. The required initial command was run:

```text
$ python3 -m unittest tests.test_hook_source -v
test_missing_project_is_rejected_even_with_named_binary ... FAIL
test_unrelated_project_cannot_satisfy_hook_source_gate ... FAIL
AssertionError: False is not true : hook-source verifier is not implemented
Ran 2 tests in 0.006s
FAILED (failures=2)
```

Exit **1**, expected RED because the verifier did not exist. No production
verifier was implemented. GREEN, x86/import/artifact-output fixtures, a real
rebuild, and PE acceptance checks were **not reached**. On the coordinating
agent's explicit instruction to stop at the hard gate, the temporary test file
was removed so that research does not leave intentionally failing tracked
tests. This section preserves the RED evidence; it is not a passing verifier.

## Gate decision and requirements for resumption

| Required evidence | Result |
| --- | --- |
| Exact repository/tag/commit and source license | Established as above |
| Maintainable actual hook project | Located: native Visual C++ project |
| Fully pinned build inputs and source-built dependencies | Not established |
| Isolated real x64 rebuild | Blocked: build tools unavailable |
| Rebuilt DLL architecture, exports, dependency allowlist | Not measured; no rebuilt DLL |
| Rebuilt DLL SHA-256 and comparison to shipped hook | Not available |

Resume only with an authorized isolated Windows native build environment
containing the required compiler, SDK, ATL, pinned Boost, and a source-built
Detours library. Then implement the tested verifier, run the real build, and
inspect the resulting `ItemAssistantHook_x64.dll` against an independently
acquired pinned release hook. Source discovery alone does not establish the
release hook's exact build provenance. Phase zero remains **BLOCKED** and
Tasks 2–6 have not been started.

## Authorized Windows CI continuation

The user subsequently authorized a temporary manually dispatched Windows build
on `feature/live-inventory-selling`, without merging or deploying. The workflow
`hook-source-feasibility.yml` is manual-only and its job rejects other branch
refs. It uses `windows-2022`, pinned action commits, pinned upstream commit/tag,
Boost 1.78.0 source archive with the official SHA-256
`8681f175d4bdb26c52222665793eef08490d7758529330f98d3b29dd0735bccc`,
source-built Detours 4.0.1, and source-built Boost static libraries with the
shared MSVC runtime. The build copy explicitly replaces developer-machine
include/library paths, disables user property sheet discovery, and retargets
v140 to the runner's v143 14.44 family with SDK 10.0.26100.0. Exact compiler,
linker, VS, SDK, image identities and hashes are recorded as build evidence;
GitHub's hosted image itself cannot be immutably pinned by label.

The new fixture suite observed RED (8 failures due to missing verifier), then
GREEN (8 passing), including malformed PE, x86, wrong artifact name, unexpected
normal/delay imports, unexpected ordinal-only exports, and missing/wrong
project rejection. The full repository suite then ran 62 tests, 61 passing,
with the existing absent-release-archive skip. This validates the verifier's
fixture behavior, not a successful native rebuild. CI results follow when
available.

### Independent pinned release baseline

During the authorized CI continuation, the official pinned installer was
downloaded into `/tmp/live-inventory-GDItemAssistant-1.5.9816.11710.exe` and its
SHA-256 was independently verified against `bridge/upstream.json`:
`80c1d1bacc31f135597afb5a04f23b6754181a078a4ab5f7359be3382971081b`.
It was **not executed**. Read-only extraction used innoextract 1.9 (OS package
1.9-16 extracted under `/tmp`, not installed); the package hash was
`99204438cd7fcce062a3ba35a11c266ff6c41e5f88b3d16a32b680c98bdcc996`.
The installer contents were extracted into `/tmp/live-inventory-upstream-release`.

`app/ItemAssistantHook_x64.dll` was inspected independently with `objdump -p`
and the fixture-tested verifier, without loading it. Both identify an AMD64
PE32+ DLL with zero exported functions, 13 imports, and no delay imports.
Its SHA-256 is
`96131c8b65d14890e80f786dea5a5ba2640089ccb8ba7c3fb87b5651d461d5b1`.
The exact import list and acquisition metadata are preserved in
`item-assistant-hook-release-pe.json`. The `originalDllSha256` in existing
bridge metadata refers to the managed Item Assistant assembly, not this
independently measured native hook hash. Neither the installer nor any of its
extracted binaries is vendored in this repository.

## Final outcome: phase zero passed

[Windows run 46053517873](https://github.com/lbr88-labs/decky-grim-dawn-item-assistant/actions/runs/46053517873)
completed **success** on source-build harness commit
`46703e9cbf7ced4cfe8ec7969a4040b1f74a2006`; the native step ran from
19:00:26 to 19:02:40 UTC on 2026-11-27. The
[build artifact and evidence](https://github.com/lbr88-labs/decky-grim-dawn-item-assistant/actions/runs/46053517873/artifacts/15225626232)
contains the DLL, dumpbin headers/exports/imports/dependents, build transcript,
MSBuild binary log, transformed build-only project, licenses, dependency graph,
and build-input hashes. Artifact retention is 14 days. Durable text/JSON
records are committed under `hook-build-46053517873/`; no binaries are vendored.

The successful command was:

```bash
bash scripts/verify-hook-source.sh "$RUNNER_TEMP/iagd-hook-source" "$RUNNER_TEMP/hook-evidence"
```

The verifier first checks the pinned project hash, exact commit and clean source
checkout. It uses a new output directory and builds a copy of `HookDll`, deletes
the prebuilt Detours library from that copy, rebuilds Detours with
`nmake.exe /nologo DETOURS_TARGET_PROCESSOR=X64`, and builds Boost from source:

```text
cmd.exe /d /c bootstrap.bat vc143
b2.exe toolset=msvc-14.3 address-model=64 variant=release link=static runtime-link=shared threading=multi cxxstd=14 --with-filesystem --with-system --with-thread --with-date_time --with-chrono --with-atomic -j2 stage
MSBuild.exe <build-copy>/HookDll/Hook/Custom.vcxproj -t:Rebuild -m:2 -nologo -p:Configuration=Release -p:Platform=x64 -p:PlatformToolset=v143 -p:VCToolsVersion=14.44.35207 -p:WindowsTargetPlatformVersion=10.0.26100.0 -p:UserRootDir=<output>/empty-user/ -p:OutDir=<output>/out/ -p:IntDir=<output>/obj/ -bl:<output>/hook-build.binlog
```

Each command returned zero. Developer-machine include/library paths are
replaced only in the copied project with the source-built Boost/Detours paths
and selected compiler/SDK defaults. User property sheets are disabled. The
actual upstream C++ sources are unchanged. The final Boost source input is the
[official 1.78.0 ZIP](https://archives.boost.io/release/1.78.0/source/boost_1_78_0.zip.json),
SHA-256 `f22143b5528e081123c3c5ed437e92f648fe69748e95fa6e2bd41484e2986cc3`.
Native 7-Zip extraction took about 24 seconds, with 300-second download and
extraction bounds. The extractor executable hash is recorded with the inputs.

| Verified input/property | Result |
| --- | --- |
| Runner image | Windows 2022, `20261123.376.1` |
| Visual Studio / MSBuild | `17.14.37906.3` / `17.14.60.43110` |
| Toolset / compiler | v143, VCTools `14.44.35207`, compiler `19.44.35230` |
| SDK | `10.0.26100.0` |
| Compiler SHA-256 | `e87e78b3ef6580b75aebda843f8a22e874612d9f766344046551399f898eb226` |
| Linker SHA-256 | `49a5df25c3182a22684375b1d62a025016deffccea247894fe5ca2c85610c6a6` |
| Source-built Detours SHA-256 | `5d032b60762e930de7ee950189b3c02fecc8d493d4346ce413df5d5657d740a3` |
| Rebuilt hook SHA-256 | `55f743a43e99f7d36db91f47228792469a6d08033fa50de09b35a3930fc1b2e5` |
| PE machine / optional header | `0x8664` AMD64 / `0x20b` PE32+, DLL flag set |
| Exported symbols / ordinal-only exports | None / none |
| Delay imports | None |

The rebuilt DLL has the pinned release's exact 13 imported DLL names listed in
`item-assistant-hook-release-pe.json`, plus `vcruntime140_1.dll` from the explicit
v140-to-v143 retarget. The complete 14-name list is in
`hook-build-46053517873/pe-evidence.json`. No Boost or Detours DLL is required.
`dependency-closure.json` records the resolved/hashes-checked MSVC runtime
closure through `msvcp140.dll`, `vcruntime140.dll`, and `vcruntime140_1.dll`,
stopping explicitly at Windows system DLLs and API-set contracts. The known
dynamic game/engine modules and optional `dbghelp.dll` are recorded separately;
they were not loaded or inspected against the active game. Local independent
`sha256sum`, `objdump -f`, and the fixture-tested PE inspector reproduced the
uploaded artifact hash and AMD64/PE32+ result.

The build had zero errors and two upstream warnings: STL4038 (`<filesystem>`
under the project's pre-C++17 mode) and C4267 (size_t-to-unsigned conversion in
`OnDemandSeedInfo.cpp:415`). These were not hidden or altered in this research.
Byte identity with the release is not claimed: the compiler is explicitly
retargeted, source embeds build date/time, and build paths/tool inputs differ.
GitHub's hosted image label is mutable; its observed identity and tool hashes
are preserved. Runtime compatibility and the extra CRT requirement remain
future deployment checks, not proven by compilation.

### CI iteration and final verification

| Run | Result / evidence |
| --- | --- |
| `46050786507` | Fixture launcher selected ambiguous Windows `bash`; fixed to explicit Git Bash. |
| `46050960856` | vcvars nested quoting failed before compilation; fixed using isolated batch file. |
| `46051099269` | Fail-closed SDK equality check; fixed SDK to documented positional argument. |
| `46051321070` | Detours built; MSYS tar misread `D:` as remote host; selected native extractor. |
| `46051513225` | Cancelled after 15 minutes; transcript proved Windows tar stalled extracting Boost. |
| `46053517873` | Success: checksum-pinned ZIP/native 7-Zip, source dependencies and x64 hook rebuilt and verified. |

GitHub rejected the new workflow filename with HTTP 404 because it was absent
from the default branch. With explicit authorization, the manual-only,
feature-ref-gated native workflow temporarily occupied registered `ci.yml` on
this feature branch. It was dispatched through workflow ID `338698435` with
`ref=feature/live-inventory-selling`; main was untouched. Ordinary `ci.yml` is
now restored, and the native workflow is retained as
`.github/workflows/hook-source-feasibility.yml`. Reusing this registration
workaround is necessary for dispatch before that filename exists on the default
branch. No merge, release, deployment or injection was performed.

TDD observed eight resumed fixture failures before verifier implementation,
then eight passing tests. Two runtime-closure tests then failed on the missing
CLI behavior before implementation, followed by all ten passing. Windows run 6
also passed all ten fixtures. Final `python3 -m unittest discover -v` returned
zero: **64 tests, 63 passed, one existing absent-release-archive skip**. A
transient bridge-workflow text-contract failure caused by the temporary CI
replacement was resolved by restoring ordinary CI; no test was weakened.
`bash -n scripts/verify-hook-source.sh` and `git diff --check` passed. No work on
Task 2 or later was started, and no installed game/Item Assistant files,
compatdata, Steam client state, running processes, or active game were accessed.
