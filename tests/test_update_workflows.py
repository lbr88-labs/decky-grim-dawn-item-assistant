import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


class UpdateWorkflowTests(unittest.TestCase):
    def test_candidate_detection_is_scheduled_and_manual(self) -> None:
        workflow = (ROOT / ".github/workflows/upstream-candidate.yml").read_text()
        self.assertIn("schedule:", workflow)
        self.assertIn("workflow_dispatch:", workflow)
        self.assertIn("bridge/upstream.json", workflow)

    def test_promotion_publishes_only_after_deck_runtime_gate(self) -> None:
        workflow = (ROOT / ".github/workflows/promote-update.yml").read_text()
        self.assertIn("self-hosted", workflow)
        self.assertIn("steam-deck", workflow)
        self.assertIn("needs: deck-compatibility", workflow)
        self.assertIn("gh release create", workflow)
        self.assertIn("--draft=false", workflow)
        self.assertNotIn("gdia-update-signing", workflow)
        self.assertNotIn("gh-pages", workflow)
        self.assertNotIn("sign-update-manifest", workflow)
        self.assertNotIn("marius00/grim-dawn-item-assistant-steam-deck", workflow)
        self.assertIn("lbr88-labs/grim-dawn-item-assistant-steam-deck", workflow)

    def test_manifest_builder_emits_rollback_safe_pair(self) -> None:
        script = (ROOT / "scripts/build-update-manifest.py").read_text()
        self.assertIn('"rollback": "safe"', script)
        self.assertIn("originalDllSha256", script)
        self.assertIn("patchedDllSha256", script)
        self.assertIn('"repository": "lbr88-labs/decky-grim-dawn-item-assistant"', script)
        self.assertIn('"releaseTag"', script)

    def test_decky_installer_uses_shared_update_lock(self) -> None:
        installer = (ROOT / "scripts/install.sh").read_text()
        self.assertIn("gdia-steam-deck/update/update.lock", installer)
        self.assertIn("flock", installer)


if __name__ == "__main__":
    unittest.main()
