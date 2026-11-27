import json
import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


class BridgeReleaseMetadataTests(unittest.TestCase):
    def test_bridge_sources_are_pinned_to_current_item_assistant_release(self) -> None:
        metadata = json.loads((ROOT / "bridge/upstream.json").read_text(encoding="utf-8"))
        self.assertEqual(metadata["itemAssistantVersion"], "1.5.9816.11710")
        self.assertEqual(metadata["sourceCommit"], "f677830c7c46115f66846dcc829dc322f523c427")

        apply_script = (ROOT / "scripts/apply-item-assistant-bridge.sh").read_text(encoding="utf-8")
        self.assertIn('metadata_file="${repo_root}/bridge/upstream.json"', apply_script)
        self.assertNotRegex(apply_script, r'expected_commit="[0-9a-f]{40}"')

    def test_release_workflow_uses_the_same_metadata_file(self) -> None:
        workflow = (ROOT / ".github/workflows/release.yml").read_text(encoding="utf-8")
        self.assertIn("bridge/upstream.json", workflow)
        self.assertNotIn("b6f4e6f0fbb8f9b43d92af2f1380ef2a6f8eb1cb", workflow)

    def test_bridge_build_does_not_override_dependency_assembly_versions(self) -> None:
        workflow = (ROOT / ".github/workflows/release.yml").read_text(encoding="utf-8")
        build_step = re.search(
            r"- name: Build patched Item Assistant(?P<body>.*?)- name: Verify bridge output",
            workflow,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(build_step)
        body = build_step.group("body")
        self.assertNotRegex(body, r"(?i)(?:^|\s)-p:(?:version|assemblyversion|fileversion|informationalversion)=")

        verifier = (ROOT / "scripts/verify-bridge-build.ps1").read_text(encoding="utf-8")
        for dependency in ("Cloud", "DataAccess", "DllInjector", "EvilsoftCommons", "Parser", "StatTranslator"):
            self.assertIn(f'"{dependency}" = "1.0.0.0"', verifier)

    def test_bridge_patch_removes_wine_software_rendering_override(self) -> None:
        patch = (ROOT / "patches/item-assistant-decky-bridge.patch").read_text(encoding="utf-8")
        self.assertIn('-                        AdditionalBrowserArguments = "--no-sandbox --disable-gpu', patch)
        self.assertNotIn('+                        AdditionalBrowserArguments = "--no-sandbox --disable-gpu', patch)


if __name__ == "__main__":
    unittest.main()
