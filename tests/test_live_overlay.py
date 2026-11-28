import importlib.util
import tempfile
import unittest
from pathlib import Path
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]


class OverlayTests(unittest.TestCase):
    def test_inventory_reader_and_identity_are_owned_by_hot_reloadable_module(self):
        resident=(ROOT/'hook/live/LiveContextReader.cpp').read_text()
        module=(ROOT/'hook/modules/InventoryActions.cpp').read_text()
        abi=(ROOT/'hook/live/LiveActionAbi.h').read_text()
        self.assertNotIn('LiveInventoryReaderCore.h',resident)
        self.assertNotIn('CaptureInventory(',resident)
        self.assertNotIn('resolveItem',abi)
        self.assertIn('CaptureOwnedCharacterInventory(memory,player,raw)',module)
        self.assertIn('{"inventory.snapshot",Snapshot}',module)
        self.assertIn('{"item.quick_drop",QuickDrop}',module)
        self.assertIn('{"transfer.open",OpenTransfer}',module)
        self.assertIn('?SetTransferOpen@GameEngine@GAME@@QEAAX_N@Z',module)
        self.assertIn('handlerVtable+46',module)
        self.assertIn('drop(handler,selected->stack)',module)
        self.assertNotIn('drop(handler,internalId)',module)
        self.assertIn('vtable+126',module)
        self.assertIn('reinterpret_cast<std::uintptr_t>(handler)+0x30',module)
        self.assertNotIn('?CreatePrimaryCursorHandler@Item@GAME@@UEAAPEAVCursorHandler@2@PEBVCharacter@2@@Z',module)
        self.assertNotIn('?QuickDropInTransfer@CursorHandlerItemMove@GAME@@UEAA_NI@Z',module)
        self.assertIn('GDIA_INVENTORY_MODULE_REVISION',module)

    def test_inventory_view_probe_reports_primary_and_extra_sack_layout(self):
        module=(ROOT/'hook/modules/InventoryActions.cpp').read_text()
        debug=module[module.index('int GDIA_ACTION_CALL DebugViews'):module.index('int GDIA_ACTION_CALL QuickDrop')]
        self.assertIn('player+0xda0,primarySack',debug)
        self.assertNotIn('CaptureInventory(memory,player,raw)',debug)
        self.assertIn('\\"primaryNodes\\":',debug)
        self.assertIn('\\"extraBags\\":',debug)
        self.assertIn('\\"primaryHeadNil\\":',debug)

    def test_inventory_view_probe_reports_character_id_vector(self):
        module=(ROOT/'hook/modules/InventoryActions.cpp').read_text()
        debug=module[module.index('int GDIA_ACTION_CALL DebugViews'):module.index('int GDIA_ACTION_CALL QuickDrop')]
        self.assertIn('InventoryVector(memory,player+0xd88',debug)
        self.assertIn('\\"ownedIds\\":',debug)
        self.assertIn('InventoryVector(memory,player+0x5d0,12',debug)

    def test_inventory_reader_includes_inline_primary_sack(self):
        reader=(ROOT/'hook/live/LiveInventoryReaderCore.h').read_text()
        self.assertIn('maps{primarySack+0x20}',reader)
        self.assertIn('inventoryMaps.size()>9',reader)

    def test_operational_overlay_adds_private_worker_pump_and_read_only_inventory(self):
        spec=importlib.util.spec_from_file_location('overlay',ROOT/'scripts/prepare-live-hook.py')
        overlay=importlib.util.module_from_spec(spec);spec.loader.exec_module(overlay)
        with tempfile.TemporaryDirectory() as temporary:
            hook=Path(temporary)/'HookDll/Hook';hook.mkdir(parents=True)
            (hook/'Custom.vcxproj').write_text('<Project/>')
            (hook/'dllmain.cpp').write_text('#include "stdafx.h"\nvoid WorkerThreadMethod() {\nwhile ((g_hEvent != NULL) && (WaitForSingleObject(g_hEvent, INFINITE) == WAIT_OBJECT_0)) {\n}\n}')
            (hook/'InventorySack_AddItem.cpp').write_text('#include "stdafx.h"\nvoid* __fastcall InventorySack_AddItem::Hooked_GameEngine_Update(void* This, int v) {\n}')
            overlay.apply_overlay(Path(temporary),context_reader=True,inventory_pump=True)
            self.assertTrue((hook/'LiveReadPump.cpp').exists())
            self.assertTrue((hook/'LiveInventoryReaderCore.h').exists())
            self.assertTrue((hook/'LiveReagentDepositCore.h').exists())
            self.assertIn('LiveReadPumpPoll();',(hook/'dllmain.cpp').read_text())
            self.assertIn('WaitForSingleObject(g_hEvent, 10)',(hook/'dllmain.cpp').read_text())
            self.assertEqual(len(ET.parse(hook/'Custom.vcxproj').findall('.//{*}ClCompile[@Include="LiveReadPump.cpp"]')),1)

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
