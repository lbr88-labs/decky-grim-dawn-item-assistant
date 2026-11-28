import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


class NativeIntegrationTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("g++"), "portable native tests require g++")
    def test_closed_dispatcher_and_bounded_publisher(self):
        with tempfile.TemporaryDirectory() as temporary:
            executable = Path(temporary) / "integration-test"
            flags = shlex.split(os.environ.get("GDIA_NATIVE_TEST_CXXFLAGS", ""))
            probe = subprocess.run(["g++", "-std=c++14", *flags, "-x", "c++", "-fsyntax-only", "-"],
                input="#include <string>\n", capture_output=True, text=True)
            if probe.returncode:
                self.skipTest("g++ standard-library headers unavailable: " + probe.stderr.strip().splitlines()[-2])
            build = subprocess.run(["g++", "-std=c++14", "-Wall", "-Wextra", "-Werror",
                *flags,
                "-I", str(ROOT / "hook/live"), str(ROOT / "tests/native_integration_test.cpp"),
                "-o", str(executable)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            result = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout, "native integration: all assertions passed\n")
