# Item Assistant hook-source feasibility

Date: 2026-11-27. **PENDING CI: source provenance established; an isolated x64
rebuild has not yet been proven. Phase zero does not yet pass.**

No later live-inventory or selling tasks may consume this investigation as a
verified hook build. No hook was loaded, injected, deployed, or executed. Steam,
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
