#!/usr/bin/env python3
"""Add the dormant portable core to an already verified, isolated build copy."""
from pathlib import Path
import shutil
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
NS = "http://schemas.microsoft.com/developer/msbuild/2003"


def apply_overlay(source):
    hook = Path(source) / "HookDll/Hook"
    project = hook / "Custom.vcxproj"
    tree = ET.parse(project)
    root = tree.getroot()
    if root.findall(".//{*}ClCompile[@Include='LiveIntegrationOverlay.cpp']"):
        raise ValueError("Live integration overlay is already applied")
    ET.register_namespace("", NS)
    group = ET.SubElement(root, "{" + NS + "}ItemGroup")
    unit = ET.SubElement(group, "{" + NS + "}ClCompile", Include="LiveIntegrationOverlay.cpp")
    ET.SubElement(unit, "{" + NS + "}PrecompiledHeader").text = "NotUsing"
    for name in ("LiveIntegrationCore.h", "LiveIntegrationOverlay.cpp"):
        shutil.copyfile(ROOT / "hook/live" / name, hook / name)
    tree.write(project, encoding="utf-8", xml_declaration=True)


if __name__ == "__main__":
    apply_overlay(Path(sys.argv[1]))
