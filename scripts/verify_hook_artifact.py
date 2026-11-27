#!/usr/bin/env python3
"""Fail-closed source and PE inspection; never loads or executes a DLL."""

import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
PROJECT = "HookDll/Hook/Custom.vcxproj"
PROJECT_SHA256 = "a9f7cb0f05e7730ccf09fb69be80ba6554ce25a01dc53431d496634bb97c6e18"
ALLOWED_IMPORTS = {
    "kernel32.dll", "user32.dll", "advapi32.dll", "shell32.dll", "ole32.dll",
    "oleaut32.dll", "shlwapi.dll", "msvcp140.dll", "vcruntime140.dll",
    "vcruntime140_1.dll", "ucrtbase.dll",
    *(f"api-ms-win-crt-{part}-l1-1-0.dll" for part in (
        "runtime", "stdio", "string", "heap", "convert", "time", "locale",
        "math", "filesystem", "environment", "utility", "multibyte", "conio",
    )),
}


def check_source(source):
    project = source / PROJECT
    if not project.is_file():
        raise ValueError(f"Missing hook project: {PROJECT}")
    if hashlib.sha256(project.read_bytes()).hexdigest() != PROJECT_SHA256:
        raise ValueError("Wrong or modified hook project")
    # The project hash binds Release|x64 DLL settings, source list and imports.
    ET.parse(project)
    metadata = json.loads((ROOT / "bridge/upstream.json").read_text())
    def git(*args):
        return subprocess.check_output(["git", "-C", str(source), *args], text=True).strip()
    if git("rev-parse", "HEAD") != metadata["sourceCommit"]:
        raise ValueError("Source commit does not match bridge/upstream.json")
    if git("status", "--porcelain", "--untracked-files=all"):
        raise ValueError("Source checkout must be clean, including untracked files")
    print(json.dumps({"sourceCommit": metadata["sourceCommit"], "project": PROJECT,
                      "projectSha256": PROJECT_SHA256}))


def read_pe(path):
    data = path.read_bytes()
    def unpack(fmt, offset):
        if offset < 0 or offset + struct.calcsize(fmt) > len(data):
            raise ValueError("Truncated PE structure")
        return struct.unpack_from(fmt, data, offset)
    if data[:2] != b"MZ":
        raise ValueError("Missing PE DOS signature")
    pe, = unpack("<I", 0x3C)
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("Missing PE signature")
    machine, count, _, _, _, opt_size, flags = unpack("<HHIIIHH", pe + 4)
    opt = pe + 24
    magic, = unpack("<H", opt)
    if magic not in (0x20B, 0x10B):
        raise ValueError("Invalid PE optional header")
    if not 0 < count <= 96:
        raise ValueError("Invalid PE section count")
    sections = [unpack("<IIII", opt + opt_size + n * 40 + 8) for n in range(count)]
    def offset(rva, size=1):
        for virtual_size, va, raw_size, raw in sections:
            if va <= rva and rva + size <= va + min(virtual_size, raw_size):
                result = raw + rva - va
                if result + size <= len(data):
                    return result
        raise ValueError(f"Unmapped PE RVA: {rva:#x}")
    def string(rva):
        start = offset(rva)
        end = data.find(b"\0", start, min(start + 4096, len(data)))
        if end < 0:
            raise ValueError("Unterminated PE string")
        return data[start:end].decode("ascii").lower()
    dd = opt + (112 if magic == 0x20B else 96)
    directories, = unpack("<I", dd - 4)
    if directories < 14 or dd + 14 * 8 > opt + opt_size:
        raise ValueError("Missing PE data directories")
    def directory(index):
        return unpack("<II", dd + index * 8)
    imports = set()
    delayed = set()
    for index, width, name_index, target in ((1, 20, 3, imports), (13, 32, 1, delayed)):
        rva, size = directory(index)
        if not rva and not size:
            continue
        if not rva or size < width or size > 1024 * 1024:
            raise ValueError("Invalid PE import directory")
        for n in range(min(size // width, 4096)):
            values = unpack("<" + "I" * (width // 4), offset(rva + n * width, width))
            if not any(values):
                break
            if index == 13 and values[0] != 1:
                raise ValueError("Unsupported PE delay import attributes")
            target.add(string(values[name_index]))
        else:
            raise ValueError("Unterminated PE import directory")
    export_rva, export_size = directory(0)
    exports = 0
    if export_rva:
        exports, = unpack("<I", offset(export_rva, 40) + 20)
    elif export_size:
        raise ValueError("Invalid PE export directory")
    return {"machine": f"0x{machine:04x}", "peMagic": f"0x{magic:x}",
            "isDll": bool(flags & 0x2000), "imports": sorted(imports),
            "delayImports": sorted(delayed), "exportFunctionCount": exports,
            "exports": [] if not exports else None,
            "sha256": hashlib.sha256(data).hexdigest()}


def check_artifact(path, evidence):
    if path.name != "ItemAssistantHook_x64.dll":
        raise ValueError("Wrong artifact name; expected ItemAssistantHook_x64.dll")
    report = read_pe(path)
    if report["machine"] != "0x8664" or report["peMagic"] != "0x20b" or not report["isDll"]:
        raise ValueError("Wrong PE machine/type; expected AMD64 PE32+ DLL")
    if report["exportFunctionCount"]:
        raise ValueError("Unexpected hook export functions (expected zero, including ordinal-only)")
    unknown = (set(report["imports"]) | set(report["delayImports"])) - ALLOWED_IMPORTS
    if unknown:
        raise ValueError(f"Unexpected PE imports: {sorted(unknown)}")
    if not report["imports"]:
        raise ValueError("Missing PE imports")
    evidence.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report))


def dependency_closure(path, system, evidence):
    """Resolve static non-OS runtime dependencies, stopping at Windows APIs.

    This is a dependency graph at the Windows system boundary, not a loader
    simulation. API-set contracts and OS forwarders belong to that boundary.
    """
    nodes = {}
    def visit(name, file):
        if name in nodes:
            return
        report = read_pe(file)
        if report["machine"] != "0x8664":
            raise ValueError(f"Wrong dependency machine: {name}")
        dependencies = sorted(set(report["imports"] + report["delayImports"]))
        nodes[name] = {"kind": "hook" if file == path else "msvc-runtime",
                       "sha256": report["sha256"], "imports": dependencies}
        for dependency in dependencies:
            if dependency not in ALLOWED_IMPORTS:
                raise ValueError(f"Unexpected transitive import: {dependency}")
            if dependency.startswith("api-ms-win-"):
                nodes.setdefault(dependency, {"kind": "windows-api-set-contract"})
                continue
            resolved = system / dependency
            if not resolved.is_file():
                raise ValueError(f"Unresolved dependency: {dependency}")
            if dependency.startswith(("msvcp", "vcruntime")):
                visit(dependency, resolved)
            else:
                nodes.setdefault(dependency, {"kind": "windows-system-boundary",
                    "path": str(resolved), "sha256": hashlib.sha256(resolved.read_bytes()).hexdigest()})
    visit(path.name, path)
    report = {"boundary": "Windows system DLLs/API-set contracts; static MSVC runtime closure",
              "nodes": nodes,
              "dynamicDependencies": ["game.dll", "engine.dll", "dbghelp.dll"],
              "dynamicDependenciesInspected": False}
    evidence.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    try:
        if len(sys.argv) == 3 and sys.argv[1] == "source":
            check_source(Path(sys.argv[2]).resolve())
        elif len(sys.argv) == 4 and sys.argv[1] == "artifact":
            check_artifact(Path(sys.argv[2]), Path(sys.argv[3]))
        elif len(sys.argv) == 5 and sys.argv[1] == "closure":
            dependency_closure(Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4]))
        else:
            raise ValueError("Usage: verify_hook_artifact.py source SOURCE | artifact DLL EVIDENCE_JSON")
    except (ValueError, OSError, struct.error, UnicodeError, ET.ParseError, subprocess.SubprocessError) as exc:
        print(f"Hook verification failed: {exc}", file=sys.stderr)
        sys.exit(1)
