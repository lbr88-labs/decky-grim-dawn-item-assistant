import importlib.util
import logging
from pathlib import Path
import sys
import tempfile
import types
import unittest
from unittest.mock import patch

from backend.controller import GdiaController
from backend.integration_service import IntegrationService
from .helpers import make_paths
from .test_integration_service import Harness, GAME


class LivePluginTests(unittest.IsolatedAsyncioTestCase):
    async def test_read_endpoints_return_typed_results_and_errors(self):
        with tempfile.TemporaryDirectory() as temporary:
            harness = Harness()
            service = IntegrationService(harness, {GAME}, {"fixture-hook"}, clock=lambda: 1000)
            controller = GdiaController(paths=make_paths(Path(temporary)), integration=service)
            spec = importlib.util.spec_from_file_location("live_plugin", Path(__file__).resolve().parents[1] / "main.py")
            module = importlib.util.module_from_spec(spec)
            with patch.dict(sys.modules, {"decky": types.SimpleNamespace(logger=logging.getLogger("test"))}):
                spec.loader.exec_module(module)
            # Exercise the real service synchronously; thread-pool wakeups are an asyncio concern.
            async def inline(function, *arguments):
                return function(*arguments)
            with patch.object(module.asyncio, "to_thread", inline):
                plugin = module.Plugin(controller)
                self.assertEqual((await plugin.get_live_manifest())["result"]["protocolMin"], 2)
                self.assertEqual((await plugin.get_live_snapshot("context"))["result"]["domain"], "context")
                self.assertEqual(await plugin.get_live_snapshot("sell"),
                                 {"ok": False, "error": {"code": "unsupported_capability"}})
                self.assertTrue((await plugin.subscribe_live_domain("context"))["ok"])
                self.assertEqual(await plugin.poll_live_events(), {"ok": True, "result": []})
                self.assertTrue((await plugin.resync_live_domain("context"))["ok"])
                self.assertEqual(await plugin.get_inventory_guidance(),
                                 {"ok": False, "error": {"code": "not_ready"}})
