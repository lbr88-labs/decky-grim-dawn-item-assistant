import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

class InventoryReaderTests(unittest.TestCase):
    def test_bounded_real_layout_traversal_rejects_corruption_without_mutation(self):
        self.assertTrue((ROOT / 'hook/live/LiveInventoryReaderCore.h').is_file(), 'inventory traversal is absent')
        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / 'inventory-test'
            built = subprocess.run(['g++', '-std=c++14', '-Wall', '-Wextra', '-Werror',
                *shlex.split(os.environ.get('GDIA_NATIVE_TEST_CXXFLAGS', '')), '-I', str(ROOT / 'hook/live'),
                str(ROOT / 'tests/native_inventory_reader_test.cpp'), '-o', str(binary)], capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stdout+built.stderr)
            ran = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stdout+ran.stderr)
            self.assertEqual(ran.stdout, 'native inventory reader: all assertions passed\n')
