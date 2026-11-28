import importlib.util
from pathlib import Path
import unittest
ROOT=Path(__file__).resolve().parents[1]
class BridgeMarkerTests(unittest.TestCase):
    def test_exact_marker_is_found_at_both_user_string_heap_byte_alignments(self):
        self.assertTrue((ROOT/'scripts/verify_bridge_marker.py').exists(),'alignment-independent marker verifier is absent')
        spec=importlib.util.spec_from_file_location('marker',ROOT/'scripts/verify_bridge_marker.py');module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        marker='Decky item transfer bridge started'.encode('utf-16le')
        for prefix in (b'AA',b'AAA'):
            self.assertEqual(module.marker_offset(prefix+marker+b'\0'),len(prefix))
        with self.assertRaises(ValueError):module.marker_offset(b'no marker')
        with self.assertRaises(ValueError):module.marker_offset('Decky item transfer bridge start'.encode('utf-16le'))
