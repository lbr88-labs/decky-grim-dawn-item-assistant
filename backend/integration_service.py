"""Read-only capability consumer and private local-file transport for protocol v2."""
from __future__ import annotations

import copy
import os
import re
import stat
import time
import uuid
from pathlib import Path
from threading import RLock

from .integration_protocol import (DOMAIN_SCHEMAS, ERROR_CODES, MANIFEST_SCHEMA,
    SNAPSHOT_SCHEMA, ProtocolError, canonical, decode, schema_hashes, validate)


class IntegrationService:
    def __init__(self, transport, game_builds, hook_builds, clock=None):
        self.transport = transport
        self.game_builds = frozenset(game_builds)
        self.hook_builds = frozenset(hook_builds)
        self.clock = clock or (lambda: int(time.time() * 1000))
        self.manifest = None
        self.subscriptions = {}
        self._cache = {}
        self._needs_resync = set(DOMAIN_SCHEMAS)
        self._blocked = set()
        self._lock = RLock()

    def _exchange(self, verb, **fields):
        request = {"protocol": 2, "requestId": str(uuid.uuid4()), "createdAtMs": self.clock(),
                   "verb": verb, **fields}
        response = self.transport.exchange(request)
        if (not isinstance(response, dict) or response.get("protocol") != 2
                or response.get("requestId") != request["requestId"] or type(response.get("ok")) is not bool):
            raise ProtocolError("invalid_response")
        key = "result" if response["ok"] else "error"
        if set(response) != {"protocol", "requestId", "ok", key}:
            raise ProtocolError("invalid_response")
        maximum = self.manifest["limits"]["maxPayloadBytes"] if self.manifest else 65536
        if len(canonical(response)) > maximum:
            raise ProtocolError("invalid_response")
        if not response["ok"]:
            error = response["error"]
            if not isinstance(error, dict) or set(error) != {"code"} or error["code"] not in ERROR_CODES:
                raise ProtocolError("invalid_response")
            raise ProtocolError(error["code"])
        return response["result"]

    def connect(self):
        with self._lock:
            self.manifest = None
            self._cache.clear()
            self.subscriptions.clear()
            self._needs_resync = set(DOMAIN_SCHEMAS)
            self._blocked.clear()
            manifest = self._exchange("discover")
            # Classify compatibility errors before structural validation for actionable diagnostics.
            if not isinstance(manifest, dict):
                raise ProtocolError("invalid_schema")
            if manifest.get("gameBuild") not in self.game_builds or manifest.get("hookBuild") not in self.hook_builds:
                raise ProtocolError("unsupported_build")
            if type(manifest.get("protocolMin")) is not int or type(manifest.get("protocolMax")) is not int:
                raise ProtocolError("invalid_schema")
            if not manifest["protocolMin"] <= 2 <= manifest["protocolMax"]:
                raise ProtocolError("protocol_mismatch")
            if manifest.get("schemaHashes") != schema_hashes():
                raise ProtocolError("schema_mismatch")
            validate(manifest, MANIFEST_SCHEMA)
            capabilities = manifest["capabilities"]
            if {cap["id"] for cap in capabilities} != set(DOMAIN_SCHEMAS) or len(capabilities) != len(DOMAIN_SCHEMAS):
                raise ProtocolError("invalid_schema")
            for cap in capabilities:
                expected = ["snapshot", "subscribe"] if cap["available"] else []
                if cap["verbs"] != expected or cap["authorization"] != "read_only" or (not cap["available"] and not cap["reason"]):
                    raise ProtocolError("invalid_schema")
            negotiated = self._exchange("negotiate", sessionId=manifest["sessionId"],
                                        schemaHashes=schema_hashes())
            if negotiated != {"protocol": 2, "sessionId": manifest["sessionId"]}:
                raise ProtocolError("invalid_response")
            self.manifest = copy.deepcopy(manifest)
            return copy.deepcopy(manifest)

    def list_modules(self):
        """Read the current native registry for any application client."""
        with self._lock:
            context = self.snapshot("context")
            reply = self._exchange("invoke", action="agent.list_modules", payload={},
                                   expectedGeneration=context["generation"],
                                   sessionId=context["sessionId"], idempotencyKey=str(uuid.uuid4()))
            if not isinstance(reply, dict) or reply.get("outcome") != "applied":
                raise ProtocolError("invalid_response")
            payload = reply.get("payload")
            if not isinstance(payload, dict) or not isinstance(payload.get("modules"), list):
                raise ProtocolError("invalid_response")
            seen_modules, seen_actions = set(), set()
            for module in payload["modules"]:
                if not isinstance(module, dict) or set(module) != {"id", "actions"}:
                    raise ProtocolError("invalid_response")
                name, actions = module["id"], module["actions"]
                if not isinstance(actions, list) or not 1 <= len(actions) <= 64:
                    raise ProtocolError("invalid_response")
                if not all(isinstance(key, str) and re.fullmatch(r"[a-z0-9._-]{1,64}", key)
                           for key in [name, *actions]):
                    raise ProtocolError("invalid_response")
                if name in seen_modules or len(set(actions)) != len(actions) or seen_actions.intersection(actions):
                    raise ProtocolError("invalid_response")
                seen_modules.add(name)
                seen_actions.update(actions)
            return payload["modules"]

    def _capability(self, domain):
        if self.manifest is None:
            raise ProtocolError("not_ready")
        cap = next((cap for cap in self.manifest["capabilities"] if cap["id"] == domain), None)
        if cap is None or not cap["available"]:
            raise ProtocolError("unsupported_capability")

    def _snapshot(self, value, domain):
        schema = {**SNAPSHOT_SCHEMA, "fields": {**SNAPSHOT_SCHEMA["fields"], "data": DOMAIN_SCHEMAS[domain]}}
        validate(value, schema)
        if value["domain"] != domain:
            raise ProtocolError("invalid_response")
        if value["sessionId"] != self.manifest["sessionId"]:
            raise ProtocolError("session_mismatch")
        if value["hookBuild"] != self.manifest["hookBuild"] or value["gameBuild"] != self.manifest["gameBuild"]:
            raise ProtocolError("unsupported_build")
        if value["freshForMs"] > self.manifest["limits"]["maxAgeMs"]:
            raise ProtocolError("invalid_schema")
        self._fresh(value)
        items = value["data"].get("items", [])
        if len(items) > self.manifest["limits"]["maxItems"] or len({item["itemId"] for item in items}) != len(items):
            raise ProtocolError("invalid_schema")
        return copy.deepcopy(value)

    def _fresh(self, snapshot):
        age = self.clock() - snapshot["capturedAtMs"]
        if not 0 <= age <= snapshot["freshForMs"]:
            raise ProtocolError("stale")

    def snapshot(self, domain):
        return self._read(domain, "snapshot")

    def resync(self, domain):
        return self._read(domain, "resync")

    def _read(self, domain, verb):
        with self._lock:
            self._capability(domain)
            try:
                response = self._exchange(verb, sessionId=self.manifest["sessionId"], domain=domain)
                if domain == "inventory" and isinstance(response, dict) and "pageIndex" in response:
                    value = self._inventory_pages(response, verb)
                else:
                    value = self._snapshot(response, domain)
            except ProtocolError as error:
                if not self._invalidate_compatibility(error):
                    self._cache.pop(domain, None)
                    self._needs_resync.add(domain)
                    self._blocked.add(domain)
                raise
            self._cache[domain] = value
            self._needs_resync.discard(domain)
            self._blocked.discard(domain)
            return copy.deepcopy(value)

    def _inventory_pages(self, first, verb):
        """Commit only a complete, fresh, identity-consistent bounded snapshot."""
        count = first.get("pageCount")
        if type(count) is not int or not 1 <= count <= 16:
            raise ProtocolError("resync_required")
        assembled = None
        header = None
        values = []
        response = first
        for index in range(count):
            if (not isinstance(response, dict) or set(response) != {"pageIndex", "pageCount", "snapshot"}
                    or type(response["pageIndex"]) is not int or response["pageIndex"] != index
                    or type(response["pageCount"]) is not int or response["pageCount"] != count):
                raise ProtocolError("resync_required")
            page = self._snapshot(response["snapshot"], "inventory")
            metadata = {key: value for key, value in page.items() if key != "data"}
            if header is None:
                header = metadata
                assembled = page
            elif metadata != header:
                raise ProtocolError("resync_required")
            items = page["data"]["items"]
            if len(items) > 16 or (index < count - 1 and len(items) != 16) or (count > 1 and not items):
                raise ProtocolError("resync_required")
            values.extend(items)
            if len(values) > self.manifest["limits"]["maxItems"] or len({item["itemId"] for item in values}) != len(values):
                raise ProtocolError("resync_required")
            if index + 1 < count:
                response = self._exchange(verb, sessionId=self.manifest["sessionId"], domain="inventory",
                                          snapshotId=header["snapshotId"], pageIndex=index + 1)
        assembled["data"] = {"items": values}
        return self._snapshot(assembled, "inventory")

    def _invalidate_compatibility(self, error):
        if error.code not in {"session_mismatch", "unsupported_build", "schema_mismatch", "protocol_mismatch"}:
            return False
        self.manifest = None
        self.subscriptions.clear()
        self._cache.clear()
        self._needs_resync = set(DOMAIN_SCHEMAS)
        self._blocked = set(DOMAIN_SCHEMAS)
        return True

    def subscribe(self, domain, interval_ms):
        with self._lock:
            self._capability(domain)
            limits = self.manifest["limits"]
            if type(interval_ms) is not int or not limits["minIntervalMs"] <= interval_ms <= 60000:
                raise ProtocolError("rate_limit")
            if len(self.subscriptions) >= limits["maxSubscriptions"] or domain in self.subscriptions.values():
                raise ProtocolError("backpressure")
            response = self._exchange("subscribe", sessionId=self.manifest["sessionId"], domain=domain, intervalMs=interval_ms)
            validate(response, {"type": "object", "fields": {"subscriptionId": {"type": "uuid"}}})
            if response["subscriptionId"] in self.subscriptions:
                raise ProtocolError("invalid_response")
            self.subscriptions[response["subscriptionId"]] = domain
            return response["subscriptionId"]

    def poll(self):
        with self._lock:
            if self.manifest is None:
                raise ProtocolError("not_ready")
            try:
                events = self._exchange("poll", sessionId=self.manifest["sessionId"])
                if not isinstance(events, list) or len(events) > self.manifest["limits"]["maxQueuedEvents"]:
                    raise ProtocolError("invalid_schema")
                for event in events:
                    if not isinstance(event, dict) or event.get("subscriptionId") not in self.subscriptions:
                        raise ProtocolError("invalid_schema")
                    domain = self.subscriptions[event["subscriptionId"]]
                    if event.get("kind") == "overflow" and set(event) == {"kind", "subscriptionId"}:
                        self._needs_resync.add(domain)
                        self._blocked.add(domain)
                    elif event.get("kind") == "snapshot" and set(event) == {"kind", "subscriptionId", "snapshot"}:
                        value = self._snapshot(event["snapshot"], domain)
                        previous = self._cache.get(domain)
                        if previous and (value["generation"] != previous["generation"] or
                                         value["characterId"] != previous["characterId"] or
                                         value["sequence"] != previous["sequence"] + 1):
                            self._needs_resync.add(domain)
                            self._blocked.add(domain)
                        elif domain not in self._blocked:
                            self._cache[domain] = value
                            self._needs_resync.discard(domain)
                    else:
                        raise ProtocolError("invalid_schema")
                # Never return a batch containing snapshots from a broken stream.
                # The public polling endpoint exposes the same barrier as cached().
                if self._blocked:
                    raise ProtocolError("resync_required")
            except ProtocolError as error:
                self._needs_resync.update(self._cache)
                self._needs_resync.update(self.subscriptions.values())
                self._blocked.update(self._cache)
                self._blocked.update(self.subscriptions.values())
                self._cache.clear()
                self._invalidate_compatibility(error)
                raise
            return copy.deepcopy(events)

    def cached(self, domain):
        with self._lock:
            self._capability(domain)
            if domain in self._needs_resync or domain not in self._cache:
                raise ProtocolError("resync_required")
            self._fresh(self._cache[domain])
            return copy.deepcopy(self._cache[domain])


class PrivateFileTransport:
    """Lazy transport: construction never opens an installation or starts a process."""
    def __init__(self, root: Path, timeout=2.0):
        self.root = Path(root)
        self.timeout = max(0.05, min(timeout, 5.0))
        if any(path.is_symlink() for path in (self.root, *self.root.parents)):
            raise ProtocolError("invalid_schema")

    @staticmethod
    def _directory(path):
        try:
            info = path.lstat()
        except FileNotFoundError as error:
            # The Windows relay owns creation so Wine records the protected
            # DACL at CreateDirectory time. POSIX creation here produces an
            # unprotected Windows descriptor which the native pump must reject.
            raise ProtocolError("not_ready") from error
        if not stat.S_ISDIR(info.st_mode) or info.st_uid != os.getuid():
            raise ProtocolError("invalid_schema")
        if stat.S_IMODE(info.st_mode) & 0o077:
            raise ProtocolError("invalid_schema")

    def exchange(self, request):
        if any(path.is_symlink() for path in (self.root, *self.root.parents)):
            raise ProtocolError("invalid_schema")
        encoded = canonical(request)
        if len(encoded) > 65536:
            raise ProtocolError("invalid_schema")
        request_id = str(uuid.UUID(request["requestId"]))
        if request_id != request["requestId"]:
            raise ProtocolError("invalid_schema")
        for directory in (self.root, self.root / "requests", self.root / "responses"):
            self._directory(directory)
        destination = self.root / "requests" / (request_id + ".json")
        temporary = destination.with_suffix(".tmp")
        response = self.root / "responses" / destination.name
        try:
            descriptor = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
            with os.fdopen(descriptor, "wb") as handle:
                handle.write(encoded)
                handle.flush()
                os.fsync(handle.fileno())
            os.replace(temporary, destination)
            deadline = time.monotonic() + self.timeout
            while time.monotonic() < deadline:
                try:
                    descriptor = os.open(response, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
                except FileNotFoundError:
                    time.sleep(0.01)
                    continue
                with os.fdopen(descriptor, "rb") as handle:
                    info = os.fstat(handle.fileno())
                    if not stat.S_ISREG(info.st_mode) or info.st_uid != os.getuid() or info.st_mode & 0o077:
                        raise ProtocolError("invalid_response")
                    raw = handle.read(65537)
                if len(raw) > 65536:
                    raise ProtocolError("invalid_response")
                return decode(raw)
            raise ProtocolError("timeout")
        except (OSError, ValueError, KeyError) as error:
            if isinstance(error, ProtocolError):
                raise
            raise ProtocolError("invalid_response") from None
        finally:
            temporary.unlink(missing_ok=True)
            destination.unlink(missing_ok=True)
            response.unlink(missing_ok=True)
