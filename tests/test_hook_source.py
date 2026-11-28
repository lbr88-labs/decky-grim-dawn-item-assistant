"""Hand-built PE fixtures exercise inspection without loading any native code."""

import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
INSPECTOR = ROOT / "scripts/verify_hook_artifact.py"
VERIFIER = ROOT / "scripts/verify-hook-source.sh"
BUILDER = ROOT / "scripts/build-hook-source.ps1"


def pe_fixture(*, machine=0x8664, imported=b"KERNEL32.dll", exports=0):
    """One section, PE32+ DLL; explicit table offsets are independent fixtures."""
    data = bytearray(0x600)
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, 0x80)
    data[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<HHIIIHH", data, 0x84, machine, 1, 0, 0, 0, 0xF0, 0x2022)
    struct.pack_into("<H", data, 0x98, 0x20B)
    struct.pack_into("<I", data, 0x98 + 60, 0x200)
    struct.pack_into("<I", data, 0x98 + 108, 16)
    struct.pack_into("<II", data, 0x98 + 112, 0x1200, 40)
    struct.pack_into("<II", data, 0x98 + 120, 0x1100, 40)
    data[0x188:0x190] = b".rdata\0\0"
    struct.pack_into("<IIII", data, 0x190, 0x400, 0x1000, 0x400, 0x200)
    struct.pack_into("<IIIII", data, 0x300, 0, 0, 0, 0x1180, 0)
    data[0x380:0x380 + len(imported) + 1] = imported + b"\0"
    struct.pack_into("<I", data, 0x400 + 20, exports)
    return bytes(data)


class HookSourceTests(unittest.TestCase):
    def test_windows_build_executes_inventory_action_contract(self):
        script = BUILDER.read_text()
        self.assertIn('windows_inventory_actions_test.cpp', script)
        self.assertIn('inventory-actions-test.exe', script)
        self.assertIn('Invoke-Checked "$OutputDir/inventory-actions-test.exe"', script)

    def test_native_hook_build_uses_a_self_contained_static_msvc_runtime(self):
        script = BUILDER.read_text()
        self.assertIn("runtime-link=static", script)
        self.assertIn("RuntimeLibrary = 'MultiThreaded'", script)
        self.assertNotIn("runtime-link=shared", script)

    def inspect(self, payload, name="ItemAssistantHook_x64.dll"):
        self.assertTrue(INSPECTOR.is_file(), "PE verifier is not implemented")
        with tempfile.TemporaryDirectory(prefix="hook-pe-fixture-") as tmp:
            artifact = Path(tmp) / name
            artifact.write_bytes(payload)
            evidence = Path(tmp) / "evidence.json"
            result = subprocess.run(
                [sys.executable, str(INSPECTOR), "artifact", str(artifact), str(evidence)],
                capture_output=True, text=True,
            )
            report = json.loads(evidence.read_text()) if evidence.exists() else None
            return result, report

    def test_accepts_x64_dll_and_records_architecture_imports_exports_and_hash(self):
        result, report = self.inspect(pe_fixture())
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(report["machine"], "0x8664")
        self.assertEqual(report["imports"], ["kernel32.dll"])
        self.assertEqual(report["exports"], [])
        self.assertRegex(report["sha256"], r"^[a-f0-9]{64}$")

    def test_rejects_x86_machine(self):
        result, report = self.inspect(pe_fixture(machine=0x14C))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("machine", result.stderr.lower())
        self.assertIsNone(report)

    def test_rejects_unexpected_import(self):
        result, _ = self.inspect(pe_fixture(imported=b"untrusted.dll"))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("import", result.stderr.lower())

    def test_rejects_wrong_artifact_name(self):
        result, _ = self.inspect(pe_fixture(), "Unrelated.dll")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("name", result.stderr.lower())

    def test_rejects_exported_function_even_without_exported_name(self):
        result, _ = self.inspect(pe_fixture(exports=1))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("export", result.stderr.lower())

    def test_rejects_truncated_pe(self):
        result, _ = self.inspect(b"MZ")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("pe", result.stderr.lower())

    def test_rejects_delay_imports_outside_allowlist(self):
        payload = bytearray(pe_fixture())
        # Delay import directory index 13, one descriptor then terminator.
        struct.pack_into("<II", payload, 0x98 + 112 + 13 * 8, 0x1280, 64)
        struct.pack_into("<IIIIIIII", payload, 0x480, 1, 0x12E0, 0, 0, 0, 0, 0, 0)
        payload[0x4E0:0x4EE] = b"untrusted.dll\0"
        result, _ = self.inspect(bytes(payload))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("import", result.stderr.lower())

    def test_missing_or_wrong_project_is_rejected_before_any_build(self):
        self.assertTrue(VERIFIER.is_file(), "hook-source verifier is not implemented")
        with tempfile.TemporaryDirectory(prefix="hook-project-fixture-") as tmp:
            source = Path(tmp) / "source"
            source.mkdir()
            (source / "ItemAssistantHook_x64.dll").write_bytes(pe_fixture())
            for project in (None, '<Project><PropertyGroup><ConfigurationType>Application</ConfigurationType></PropertyGroup></Project>'):
                with self.subTest(project=project):
                    if project:
                        directory = source / "HookDll/Hook"
                        directory.mkdir(parents=True)
                        (directory / "Custom.vcxproj").write_text(project)
                    result = subprocess.run(
                        [str(Path(os.environ["ProgramFiles"]) / "Git/bin/bash.exe") if os.name == "nt" else "bash",
                         VERIFIER.as_posix(), str(source), str(Path(tmp) / "output")],
                        capture_output=True, text=True,
                    )
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn("project", result.stderr.lower(), result.stdout + result.stderr)
                    self.assertFalse((Path(tmp) / "output").exists())

    def test_records_msvc_runtime_closure_to_windows_boundary(self):
        with tempfile.TemporaryDirectory(prefix="hook-closure-fixture-") as tmp:
            directory = Path(tmp)
            artifact = directory / "ItemAssistantHook_x64.dll"
            artifact.write_bytes(pe_fixture(imported=b"MSVCP140.dll"))
            system = directory / "System32"
            system.mkdir()
            (system / "msvcp140.dll").write_bytes(pe_fixture())
            (system / "kernel32.dll").write_bytes(pe_fixture())
            report = directory / "closure.json"
            result = subprocess.run([sys.executable, str(INSPECTOR), "closure", str(artifact), str(system), str(report)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            graph = json.loads(report.read_text())
            self.assertEqual(graph["nodes"]["msvcp140.dll"]["imports"], ["kernel32.dll"])
            self.assertEqual(graph["nodes"]["kernel32.dll"]["kind"], "windows-system-boundary")

    def test_rejects_unresolved_runtime_dependency(self):
        with tempfile.TemporaryDirectory(prefix="hook-closure-fixture-") as tmp:
            artifact = Path(tmp) / "ItemAssistantHook_x64.dll"
            artifact.write_bytes(pe_fixture(imported=b"MSVCP140.dll"))
            system = Path(tmp) / "System32"
            system.mkdir()
            result = subprocess.run([sys.executable, str(INSPECTOR), "closure", str(artifact), str(system), str(Path(tmp) / "closure.json")], capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("unresolved", result.stderr.lower())


if __name__ == "__main__":
    unittest.main()
