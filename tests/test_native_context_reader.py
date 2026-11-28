import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ContextReaderTests(unittest.TestCase):
    def test_context_represents_unqualified_fields_as_unknown(self):
        from backend.integration_protocol import validate_domain
        validate_domain("context", {"worldLoaded": True, "mod": None, "hardcore": None,
            "difficulty": None, "location": None, "combat": None, "modal": None,
            "saving": None, "transferring": None})

    @unittest.skipUnless(shutil.which("g++"), "portable reader tests require g++")
    def test_qualified_build_signatures_and_world_lifecycle(self):
        self.assertTrue((ROOT / "hook/live/LiveContextReaderCore.h").is_file(),
                        "qualified context reader is absent")
        flags = shlex.split(os.environ.get("GDIA_NATIVE_TEST_CXXFLAGS", ""))
        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / "context-test"
            built = subprocess.run(["g++", "-std=c++14", "-Wall", "-Wextra", "-Werror",
                *flags, "-I", str(ROOT / "hook/live"),
                str(ROOT / "tests/native_context_reader_test.cpp"), "-o", str(binary)],
                capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout, "native context reader: all assertions passed\n")
