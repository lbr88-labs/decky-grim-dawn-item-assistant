import importlib.util
import tempfile
import unittest
from pathlib import Path
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]


class OverlayTests(unittest.TestCase):
    def test_overlay_adds_dormant_core_to_build_copy_and_rejects_repeat(self):
        path = ROOT / "scripts/prepare-live-hook.py"
        self.assertTrue(path.is_file(), "live hook overlay is absent")
        spec = importlib.util.spec_from_file_location("overlay", path)
        overlay = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(overlay)
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary)
            hook = source / "HookDll/Hook"
            hook.mkdir(parents=True)
            project = hook / "Custom.vcxproj"
            project.write_text('<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003"><ItemGroup><ClCompile Include="dllmain.cpp" /></ItemGroup></Project>')
            overlay.apply_overlay(source)
            tree = ET.parse(project)
            nodes = tree.findall(".//{*}ClCompile[@Include='LiveIntegrationOverlay.cpp']")
            self.assertEqual(len(nodes), 1)
            self.assertEqual(nodes[0].find("{*}PrecompiledHeader").text, "NotUsing")
            self.assertEqual((hook / "LiveIntegrationCore.h").read_bytes(), (ROOT / "hook/live/LiveIntegrationCore.h").read_bytes())
            with self.assertRaises(ValueError):
                overlay.apply_overlay(source)
