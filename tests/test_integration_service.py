from __future__ import annotations

import copy
import json
import tempfile
import threading
import time
import unittest
import uuid
from pathlib import Path

from backend.integration_protocol import ProtocolError, schema_hashes, validate_domain
from backend.integration_service import IntegrationService, PrivateFileTransport


SESSION = "72c52d16-7bc6-4dce-ae6d-e66972024c4a"
CHARACTER = "210848ac-e459-4e4e-8362-5e4e50d9a3f6"
GAME = "fixture-game-sha256"


def manifest():
    return {
        "protocolMin": 2, "protocolMax": 2, "hookBuild": "fixture-hook",
        "gameBuild": GAME, "sessionId": SESSION, "schemaHashes": schema_hashes(),
        "limits": {"maxPayloadBytes": 65536, "maxItems": 256, "maxSubscriptions": 4,
                   "maxQueuedEvents": 8, "minIntervalMs": 250, "maxAgeMs": 2000},
        "capabilities": [{"id": domain, "available": domain == "context",
                          "reason": "" if domain == "context" else "unproven_symbols",
                          "verbs": ["snapshot", "subscribe"] if domain == "context" else [],
                          "authorization": "read_only"} for domain in schema_hashes()],
    }


def snapshot(sequence=1, generation=1, captured=1000):
    return {"protocol": 2, "hookBuild": "fixture-hook", "gameBuild": GAME,
            "sessionId": SESSION, "characterId": CHARACTER,
            "snapshotId": str(uuid.uuid4()), "generation": generation,
            "sequence": sequence, "capturedAtMs": captured, "freshForMs": 2000,
            "domain": "context", "data": {"worldLoaded": True, "mod": "",
            "hardcore": False, "difficulty": None, "location": None,
            "combat": None, "modal": None, "saving": None, "transferring": None}}


class Harness:
    """Synthetic publisher; has no access to any game or transfer controller."""
    def __init__(self):
        self.calls = []
        self.manifest = manifest()
        self.next_snapshot = snapshot()
        self.events = []

    def exchange(self, request):
        self.calls.append(copy.deepcopy(request))
        verb = request["verb"]
        if verb == "discover":
            result = self.manifest
        elif verb == "negotiate":
            result = {"protocol": 2, "sessionId": SESSION}
        elif verb in ("snapshot", "resync"):
            result = self.next_snapshot
        elif verb == "invoke" and request["action"] == "agent.list_modules":
            result = {"outcome":"applied", "payload":{"modules":self.modules}}
        elif verb == "subscribe":
            result = {"subscriptionId": "cff050c8-546c-4ebc-8ca9-615a266a8830"}
        elif verb == "poll":
            result, self.events = self.events, []
        else:
            raise AssertionError("unexpected verb")
        return {"protocol": 2, "requestId": request["requestId"], "ok": True,
                "result": copy.deepcopy(result)}


class IntegrationServiceTests(unittest.TestCase):
    def setUp(self):
        self.transport = Harness()
        self.service = IntegrationService(self.transport, {GAME}, {"fixture-hook"}, clock=lambda: 1000)

    def assert_code(self, code, operation):
        with self.assertRaises(ProtocolError) as caught:
            operation()
        self.assertEqual(caught.exception.code, code)

    def test_module_catalog_tracks_loaded_actions_across_calls(self):
        self.service.connect()
        self.transport.modules = []
        self.assertEqual(self.service.list_modules(), [])
        self.transport.modules = [{"id":"journal", "actions":["quest.read"]}]
        self.assertEqual(self.service.list_modules(), self.transport.modules)
        self.assertEqual(self.transport.calls[-1]["expectedGeneration"], 1)
        self.transport.modules.append({"id":"other", "actions":["quest.read"]})
        self.assert_code("invalid_response", self.service.list_modules)

    def test_negotiation_discovers_unavailable_domains_and_never_sends_mutations(self):
        self.service.connect()
        result = self.service.snapshot("context")
        self.assertEqual(result["data"]["worldLoaded"], True)
        self.assert_code("unsupported_capability", lambda: self.service.snapshot("inventory"))
        self.assertEqual([call["verb"] for call in self.transport.calls],
                         ["discover", "negotiate", "snapshot"])
        self.assertNotIn("address", json.dumps(result))

    def test_negotiation_rejects_unknown_build_schema_limits_and_fields(self):
        for field, value, code in (("gameBuild", "unknown", "unsupported_build"),
                                   ("hookBuild", "unknown", "unsupported_build"),
                                   ("protocolMin", 3, "protocol_mismatch"),
                                   ("schemaHashes", {}, "schema_mismatch"),
                                   ("extra", 1, "invalid_schema")):
            with self.subTest(field=field):
                harness = Harness()
                harness.manifest[field] = value
                service = IntegrationService(harness, {GAME}, {"fixture-hook"}, clock=lambda: 1000)
                self.assert_code(code, service.connect)
                self.assertEqual(len(harness.calls), 1)
        self.transport.manifest["limits"]["maxItems"] = 100000
        self.assert_code("invalid_schema", self.service.connect)

    def test_snapshots_validate_opaque_identity_freshness_and_exact_schema(self):
        for field, value, code in (("sessionId", str(uuid.uuid4()), "session_mismatch"),
                                   ("characterId", "0x12345678", "invalid_schema"),
                                   ("capturedAtMs", -2000, "stale"),
                                   ("capturedAtMs", 2000, "stale"),
                                   ("generation", True, "invalid_schema"),
                                   ("address", "0x1234", "invalid_schema")):
            with self.subTest(field=field):
                self.service.connect()
                self.transport.next_snapshot = snapshot()
                self.transport.next_snapshot[field] = value
                self.assert_code(code, lambda: self.service.snapshot("context"))

    def test_subscription_gap_overflow_and_generation_change_require_resync(self):
        self.service.connect()
        subscription = self.service.subscribe("context", 250)
        self.transport.events = [{"kind": "snapshot", "subscriptionId": subscription,
                                  "snapshot": snapshot()}]
        self.service.poll()
        self.assertEqual(self.service.cached("context")["sequence"], 1)
        for event in ({"kind": "snapshot", "subscriptionId": subscription, "snapshot": snapshot(3)},
                      {"kind": "overflow", "subscriptionId": subscription},
                      {"kind": "snapshot", "subscriptionId": subscription, "snapshot": snapshot(4, 2)}):
            self.transport.events = [event]
            self.assert_code("resync_required", self.service.poll)
            self.assert_code("resync_required", lambda: self.service.cached("context"))
            self.transport.next_snapshot = snapshot(1, 2)
            self.service.resync("context")
            self.assertEqual(self.service.cached("context")["generation"], 2)

    def test_reconnect_discards_cached_state_and_subscriptions(self):
        self.service.connect()
        self.service.snapshot("context")
        self.service.subscribe("context", 250)
        self.service.connect()
        self.assert_code("resync_required", lambda: self.service.cached("context"))
        self.assertEqual(self.service.subscriptions, {})

    def test_overflow_before_initial_snapshot_cannot_be_cleared_by_later_event(self):
        self.service.connect()
        subscription = self.service.subscribe("context", 250)
        self.transport.events = [{"kind": "overflow", "subscriptionId": subscription},
                                 {"kind": "snapshot", "subscriptionId": subscription, "snapshot": snapshot()}]
        self.assert_code("resync_required", self.service.poll)
        self.assert_code("resync_required", lambda: self.service.cached("context"))

    def test_poll_does_not_publish_snapshots_past_a_continuity_barrier(self):
        self.service.connect()
        subscription = self.service.subscribe("context", 250)
        self.transport.events = [{"kind": "snapshot", "subscriptionId": subscription,
                                  "snapshot": snapshot()}]
        accepted = self.service.poll()
        self.assertEqual(accepted[0]["snapshot"]["sequence"], 1)
        self.transport.events = [{"kind": "snapshot", "subscriptionId": subscription,
                                  "snapshot": snapshot(3)}]
        self.assert_code("resync_required", self.service.poll)
        self.transport.events = [{"kind": "snapshot", "subscriptionId": subscription,
                                  "snapshot": snapshot(4)}]
        self.assert_code("resync_required", self.service.poll)
        self.assert_code("resync_required", lambda: self.service.cached("context"))
        self.transport.next_snapshot = snapshot(5)
        self.service.resync("context")
        self.transport.events = [{"kind": "snapshot", "subscriptionId": subscription,
                                  "snapshot": snapshot(6)}]
        self.assertEqual(self.service.poll()[0]["snapshot"]["sequence"], 6)

    def test_poll_protocol_errors_invalidate_previously_cached_state(self):
        for error, cached_error in (("session_mismatch", "not_ready"),
                                    ("unsupported_build", "not_ready"),
                                    ("schema_mismatch", "not_ready"),
                                    ("protocol_mismatch", "not_ready"),
                                    ("resync_required", "resync_required"),
                                    ("not_ready", "resync_required"),
                                    ("timeout", "resync_required")):
            with self.subTest(error=error):
                harness = Harness()
                service = IntegrationService(harness, {GAME}, {"fixture-hook"}, clock=lambda: 1000)
                service.connect()
                service.snapshot("context")
                subscription = service.subscribe("context", 250)
                original = harness.exchange
                harness.exchange = lambda request: {"protocol": 2, "requestId": request["requestId"],
                                                      "ok": False, "error": {"code": error}}
                self.assert_code(error, service.poll)
                self.assert_code(cached_error, lambda: service.cached("context"))
                if cached_error == "not_ready":
                    self.assertEqual(service.subscriptions, {})
                    self.assert_code("not_ready", service.poll)
                else:
                    harness.exchange = original
                    harness.events = [{"kind": "snapshot", "subscriptionId": subscription,
                                       "snapshot": snapshot(2)}]
                    self.assert_code("resync_required", service.poll)
                    service.resync("context")
                    self.assertEqual(service.cached("context")["sequence"], 1)

    def test_bounds_and_expired_cache_fail_closed_without_transport(self):
        self.service.connect()
        self.assert_code("rate_limit", lambda: self.service.subscribe("context", 1))
        self.assert_code("unsupported_capability", lambda: self.service.snapshot("shell"))
        self.service.snapshot("context")
        self.service.clock = lambda: 3001
        self.assert_code("stale", lambda: self.service.cached("context"))

    def test_bad_response_identity_typed_errors_and_event_bounds(self):
        self.service.connect()
        original = self.transport.exchange
        self.transport.exchange = lambda request: {"protocol": 2, "requestId": str(uuid.uuid4()),
                                                   "ok": True, "result": snapshot()}
        self.assert_code("invalid_response", lambda: self.service.snapshot("context"))
        self.transport.exchange = lambda request: {"protocol": 2, "requestId": request["requestId"],
                                                   "ok": False, "error": {"code": "not_ready"}}
        self.assert_code("not_ready", lambda: self.service.snapshot("context"))
        self.transport.exchange = original
        self.transport.events = [{}] * 9
        self.assert_code("invalid_schema", self.service.poll)

    def test_domain_descriptors_reject_unknown_or_oversized_data(self):
        validate_domain("character", {"name": "Test", "level": 1, "stats": [], "skills": []})
        self.assert_code("invalid_schema", lambda: validate_domain("character", {
            "name": "Test", "level": 1, "stats": [], "skills": [], "rawPointer": 99}))
        self.assert_code("invalid_schema", lambda: validate_domain("inventory", {"items": [{}] * 257}))


class PrivateFileTransportTests(unittest.TestCase):
    def test_atomic_private_request_and_bounded_response(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "v2"
            (root / "requests").mkdir(parents=True, mode=0o700)
            (root / "responses").mkdir(mode=0o700)
            for directory in (root, root / "requests", root / "responses"):
                directory.chmod(0o700)
            transport = PrivateFileTransport(root)
            observed = []
            def respond():
                deadline = time.monotonic() + 1
                while time.monotonic() < deadline:
                    requests = list((root / "requests").glob("*.json"))
                    if requests:
                        request = json.loads(requests[0].read_bytes())
                        observed.append(requests[0].stat().st_mode & 0o777)
                        response = root / "responses" / requests[0].name
                        pending = response.with_suffix(".tmp")
                        pending.touch(mode=0o600)
                        pending.write_text(json.dumps({"protocol": 2, "requestId": request["requestId"],
                                                       "ok": True, "result": {}}))
                        pending.replace(response)
                        return
                    time.sleep(0.005)
            worker = threading.Thread(target=respond)
            worker.start()
            response = transport.exchange({"protocol": 2, "requestId": str(uuid.uuid4()),
                                           "createdAtMs": 1000, "verb": "discover"})
            worker.join()
            self.assertTrue(response["ok"])
            self.assertEqual(observed, [0o600])
            self.assertEqual(root.stat().st_mode & 0o777, 0o700)
            self.assertEqual(list((root / "requests").iterdir()), [])
            self.assertEqual(list((root / "responses").iterdir()), [])

    def test_transport_never_precreates_windows_owned_ipc_tree(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "integration-v2"
            transport = PrivateFileTransport(root, timeout=0.05)
            with self.assertRaises(ProtocolError) as error:
                transport.exchange({"protocol": 2, "requestId": str(uuid.uuid4()),
                                    "createdAtMs": 1000, "verb": "discover"})
            self.assertEqual(str(error.exception), "not_ready")
            self.assertFalse(root.exists())

    def test_duplicate_json_keys_are_rejected(self):
        from backend.integration_protocol import decode
        with self.assertRaises(ProtocolError):
            decode(b'{"ok":true,"ok":false}')

    def test_private_transport_refuses_symlink_root(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "link").symlink_to(root, target_is_directory=True)
            with self.assertRaises(ProtocolError):
                PrivateFileTransport(root / "link")


if __name__ == "__main__":
    unittest.main()
