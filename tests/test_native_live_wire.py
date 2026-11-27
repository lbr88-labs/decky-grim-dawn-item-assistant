import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest
ROOT=Path(__file__).resolve().parents[1]
class WireTests(unittest.TestCase):
    def test_core_compiles_when_windows_min_macro_is_already_defined(self):
        with tempfile.TemporaryDirectory() as directory:
            built=subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*shlex.split(os.environ.get('GDIA_NATIVE_TEST_CXXFLAGS','')),
                '-I',str(ROOT/'hook/live'),str(ROOT/'tests/native_windows_macro_test.cpp'),'-o',str(Path(directory)/'macro-test')],capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
    def test_closed_binary_request_codec(self):
        self.assertTrue((ROOT/'hook/live/LiveReadWire.h').exists(), 'operational native wire codec is absent')
        with tempfile.TemporaryDirectory() as directory:
            binary=Path(directory)/'wire-test'
            built=subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*shlex.split(os.environ.get('GDIA_NATIVE_TEST_CXXFLAGS','')),
                '-I',str(ROOT/'hook/live'),str(ROOT/'tests/native_live_wire_test.cpp'),'-o',str(binary)],capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            ran=subprocess.run([str(binary)],capture_output=True,text=True)
            self.assertEqual(ran.returncode,0,ran.stdout+ran.stderr)
            self.assertEqual(ran.stdout,'native read wire: all assertions passed\n')
