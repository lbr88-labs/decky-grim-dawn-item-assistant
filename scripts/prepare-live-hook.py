#!/usr/bin/env python3
"""Add the dormant portable core to an already verified, isolated build copy."""
from pathlib import Path
import shutil
import sys
import xml.etree.ElementTree as ET
import json

ROOT = Path(__file__).resolve().parents[1]
NS = "http://schemas.microsoft.com/developer/msbuild/2003"


def apply_overlay(source, context_reader=False, inventory_pump=False):
    if inventory_pump and not context_reader:
        raise ValueError('Inventory pump requires the qualified context reader')
    hook = Path(source) / "HookDll/Hook"
    project = hook / "Custom.vcxproj"
    tree = ET.parse(project)
    root = tree.getroot()
    if root.findall(".//{*}ClCompile[@Include='LiveIntegrationOverlay.cpp']"):
        raise ValueError("Live integration overlay is already applied")
    patched = {}
    if context_reader:
        seams = {
            "dllmain.cpp": ("void WorkerThreadMethod() {", "LiveContextInitialize();"),
            "InventorySack_AddItem.cpp": (
                "void* __fastcall InventorySack_AddItem::Hooked_GameEngine_Update(void* This, int v) {",
                "LiveContextTick(This);"),
        }
        for name, (anchor, call) in seams.items():
            text = (hook / name).read_text(encoding="utf-8-sig")
            if text.count(anchor) != 1 or text.count('#include "stdafx.h"') != 1:
                raise ValueError(f"Unrecognized or repeated game-thread/worker seam: {name}")
            patched[name] = text.replace('#include "stdafx.h"',
                '#include "stdafx.h"\n#include "LiveContextReader.h"').replace(anchor, anchor + "\n\t" + call)
        if inventory_pump:
            anchor='while ((g_hEvent != NULL) && (WaitForSingleObject(g_hEvent, INFINITE) == WAIT_OBJECT_0)) {'
            if patched['dllmain.cpp'].count(anchor)!=1:
                raise ValueError('Unrecognized worker wait seam')
            patched['dllmain.cpp']=patched['dllmain.cpp'].replace('#include "LiveContextReader.h"',
                '#include "LiveContextReader.h"\n#include "LiveReadPump.h"').replace(anchor,
                'while (g_hEvent != NULL) {\n\t\t\tDWORD liveWait = WaitForSingleObject(g_hEvent, 10);\n'
                '\t\t\tLiveReadPumpPoll();\n\t\t\tif (liveWait != WAIT_OBJECT_0) continue;')
    ET.register_namespace("", NS)
    group = ET.SubElement(root, "{" + NS + "}ItemGroup")
    unit = ET.SubElement(group, "{" + NS + "}ClCompile", Include="LiveIntegrationOverlay.cpp")
    ET.SubElement(unit, "{" + NS + "}PrecompiledHeader").text = "NotUsing"
    for name in ("LiveIntegrationCore.h", "LiveIntegrationOverlay.cpp"):
        shutil.copyfile(ROOT / "hook/live" / name, hook / name)
    if context_reader:
        unit = ET.SubElement(group, "{" + NS + "}ClCompile", Include="LiveContextReader.cpp")
        ET.SubElement(unit, "{" + NS + "}PrecompiledHeader").text = "NotUsing"
        for name in ("LiveContextReaderCore.h", "LiveContextReader.h", "LiveContextReader.cpp", "LiveInventoryReaderCore.h"):
            shutil.copyfile(ROOT / "hook/live" / name, hook / name)
        (hook/'LiveContextFeatures.h').write_text('#pragma once\n'+('#define GDIA_LIVE_INVENTORY_PUMP 1\n' if inventory_pump else ''),encoding='utf-8')
        if inventory_pump:
            for name in ('LiveReadPump.h','LiveReadPump.cpp','LiveReadWire.h','LivePrivateWindows.h',
                         'LiveActionAbi.h','LiveActionHost.h','LiveActionHost.cpp','LiveReagentDepositCore.h'):
                shutil.copyfile(ROOT/'hook/live'/name,hook/name)
            for source in ('LiveReadPump.cpp','LiveActionHost.cpp'):
                unit=ET.SubElement(group,'{'+NS+'}ClCompile',Include=source)
                ET.SubElement(unit,'{'+NS+'}PrecompiledHeader').text='NotUsing'
        # Generate the native handshake hashes from the canonical wire schemas.
        # The generated header stays in the isolated build copy.
        sys.path.insert(0, str(ROOT))
        from backend.integration_protocol import schema_hashes
        hashes = schema_hashes()
        (hook / "LiveContextSchemas.h").write_text(
            "#pragma once\n#include <array>\n#include <string>\n"
            "inline std::array<std::string, 5> LiveContextSchemaHashes() { return {{" +
            ",".join(json.dumps(hashes[key]) for key in
                     ("character", "context", "equipment", "inventory", "vendor")) +
            "}}; }\n", encoding="utf-8")
        for name, text in patched.items():
            (hook / name).write_text(text, encoding="utf-8")
    tree.write(project, encoding="utf-8", xml_declaration=True)


if __name__ == "__main__":
    apply_overlay(Path(sys.argv[1]), context_reader="--context-reader" in sys.argv[2:], inventory_pump="--inventory-pump" in sys.argv[2:])
