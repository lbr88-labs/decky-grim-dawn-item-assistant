import importlib.util
import tempfile
import unittest
from pathlib import Path
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]


class OverlayTests(unittest.TestCase):
    def test_context_overlay_patches_only_qualified_game_thread_and_worker_seams(self):
        spec = importlib.util.spec_from_file_location("overlay", ROOT / "scripts/prepare-live-hook.py")
        overlay = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(overlay)
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary)
            hook = source / "HookDll/Hook"
            hook.mkdir(parents=True)
            (hook / "Custom.vcxproj").write_text('<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003"/>')
            (hook / "dllmain.cpp").write_text('#include "stdafx.h"\nvoid WorkerThreadMethod() {\n\ttry {\n}\n')
            (hook / "InventorySack_AddItem.cpp").write_text('#include "stdafx.h"\nvoid* __fastcall InventorySack_AddItem::Hooked_GameEngine_Update(void* This, int v) {\n\ttry {\n}\n')
            overlay.apply_overlay(source, context_reader=True)
            self.assertIn("LiveContextInitialize();", (hook / "dllmain.cpp").read_text())
            self.assertIn("LiveContextTick(This);", (hook / "InventorySack_AddItem.cpp").read_text())
            self.assertTrue((hook / "LiveContextReader.cpp").is_file())
            self.assertTrue((hook / "LiveContextReaderCore.h").is_file())
            text = (hook / "dllmain.cpp").read_text()
            self.assertLess(text.index('#include "stdafx.h"'), text.index('#include "LiveContextReader.h"'))
            tree = ET.parse(hook / "Custom.vcxproj")
            self.assertEqual(len(tree.findall(".//{*}ClCompile[@Include='LiveContextReader.cpp']")), 1)
        with tempfile.TemporaryDirectory() as temporary:
            hook = Path(temporary) / "HookDll/Hook"
            hook.mkdir(parents=True)
            (hook / "Custom.vcxproj").write_text('<Project/>')
            (hook / "dllmain.cpp").write_text("unknown upstream seam")
            (hook / "InventorySack_AddItem.cpp").write_text("unknown upstream seam")
            with self.assertRaises(ValueError):
                overlay.apply_overlay(Path(temporary), context_reader=True)
            self.assertFalse((hook / "LiveContextReader.cpp").exists())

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
