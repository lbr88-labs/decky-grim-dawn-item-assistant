import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class NativeReagentDepositTests(unittest.TestCase):
    def test_exact_build_controller_layout_fails_closed_on_corruption(self):
        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / 'reagent-deposit-test'
            built = subprocess.run([
                'g++', '-std=c++14', '-Wall', '-Wextra', '-Werror',
                *shlex.split(os.environ.get('GDIA_NATIVE_TEST_CXXFLAGS', '')),
                '-I', str(ROOT / 'hook/live'),
                str(ROOT / 'tests/native_reagent_deposit_test.cpp'), '-o', str(binary),
            ], capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertEqual(ran.stdout, 'native reagent deposit: all assertions passed\n')
