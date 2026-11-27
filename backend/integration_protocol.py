"""Closed protocol-v2 wire contracts. No game access or workflow policy lives here."""
from __future__ import annotations

import hashlib
import json
import math
import uuid


class ProtocolError(ValueError):
    def __init__(self, code: str):
        self.code = code
        super().__init__(code)


ERROR_CODES = frozenset({"invalid_schema", "invalid_response", "protocol_mismatch",
    "schema_mismatch", "unsupported_build", "unsupported_capability", "session_mismatch",
    "not_ready", "stale", "replay", "rate_limit", "resync_required", "backpressure", "timeout"})


def obj(**fields):
    return {"type": "object", "fields": fields}


def array(items, maximum):
    return {"type": "array", "items": items, "max": maximum}


def integer(minimum, maximum):
    return {"type": "integer", "min": minimum, "max": maximum}


def string(maximum=256):
    return {"type": "string", "max": maximum}


BOOL = {"type": "boolean"}
OPAQUE = {"type": "uuid"}
UNKNOWN_BOOL = {"type": "nullable", "value": BOOL}
UNKNOWN_TEXT = {"type": "nullable", "value": string()}
STAT = obj(key=string(128), value={"type": "number"}, display=string(512))
SKILL = obj(record=string(256), level=integer(0, 1000), modifier=string(512))
ITEM = obj(itemId=OPAQUE, fingerprint=string(128), record=string(256),
    prefix=string(256), suffix=string(256), component=string(256), augment=string(256),
    location=obj(container=string(64), slot=integer(0, 65535), x=integer(0, 1024), y=integer(0, 1024)),
    stack=integer(1, 1000000), rarity=string(64), itemType=string(64),
    flags=obj(quest=UNKNOWN_BOOL, bound=UNKNOWN_BOOL, equipped=UNKNOWN_BOOL,
              locked=UNKNOWN_BOOL, tradeable=UNKNOWN_BOOL),
    complete=BOOL, stats=array(STAT, 256), skillModifiers=array(SKILL, 128))

DOMAIN_SCHEMAS = {
    "character": obj(name=string(128), level=integer(1, 1000), stats=array(STAT, 256), skills=array(SKILL, 256)),
    "context": obj(worldLoaded=BOOL, mod=UNKNOWN_TEXT, hardcore=UNKNOWN_BOOL,
        difficulty=UNKNOWN_TEXT, location=UNKNOWN_TEXT, combat=UNKNOWN_BOOL,
        modal=UNKNOWN_BOOL, saving=UNKNOWN_BOOL, transferring=UNKNOWN_BOOL),
    "equipment": obj(items=array(ITEM, 64)),
    "inventory": obj(items=array(ITEM, 256)),
    "vendor": obj(open=BOOL, vendorSessionId={"type": "nullable", "value": OPAQUE},
        vendorId={"type": "nullable", "value": OPAQUE}, iron=integer(0, 9223372036854775807),
        items=array(ITEM, 256)),
}


def validate(value, schema):
    kind = schema["type"]
    valid = False
    if kind == "object":
        valid = isinstance(value, dict) and set(value) == set(schema["fields"])
        if valid:
            for key, child in schema["fields"].items():
                validate(value[key], child)
    elif kind == "array":
        valid = isinstance(value, list) and len(value) <= schema["max"]
        if valid:
            for child in value:
                validate(child, schema["items"])
    elif kind == "integer":
        valid = type(value) is int and schema["min"] <= value <= schema["max"]
    elif kind == "number":
        valid = type(value) in (int, float) and math.isfinite(value) and abs(value) <= 1e15
    elif kind == "string":
        valid = isinstance(value, str) and len(value) <= schema["max"] and "\x00" not in value
    elif kind == "boolean":
        valid = type(value) is bool
    elif kind == "uuid":
        try:
            valid = isinstance(value, str) and str(uuid.UUID(value)) == value and uuid.UUID(value).int != 0
        except (ValueError, AttributeError):
            valid = False
    elif kind == "nullable":
        if value is not None:
            validate(value, schema["value"])
        valid = True
    if not valid:
        raise ProtocolError("invalid_schema")


def canonical(value):
    try:
        return json.dumps(value, sort_keys=True, separators=(",", ":"), allow_nan=False).encode("utf-8")
    except (TypeError, ValueError):
        raise ProtocolError("invalid_schema") from None


def decode(raw):
    def unique(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ProtocolError("invalid_schema")
            result[key] = value
        return result
    try:
        if len(raw) > 65536:
            raise ProtocolError("invalid_schema")
        return json.loads(raw, object_pairs_hook=unique,
                          parse_constant=lambda _: (_ for _ in ()).throw(ProtocolError("invalid_schema")))
    except (ValueError, UnicodeError, RecursionError):
        raise ProtocolError("invalid_schema") from None


def schema_hashes():
    return {name: hashlib.sha256(canonical(schema)).hexdigest() for name, schema in DOMAIN_SCHEMAS.items()}


def validate_domain(domain, data):
    if domain not in DOMAIN_SCHEMAS:
        raise ProtocolError("unsupported_capability")
    validate(data, DOMAIN_SCHEMAS[domain])


LIMIT_SCHEMA = obj(maxPayloadBytes=integer(1024, 65536), maxItems=integer(1, 256),
    maxSubscriptions=integer(1, 4), maxQueuedEvents=integer(1, 8),
    minIntervalMs=integer(250, 60000), maxAgeMs=integer(1, 2000))
CAPABILITY_SCHEMA = obj(id=string(64), available=BOOL, reason=string(128),
    verbs=array(string(32), 2), authorization=string(32))
MANIFEST_SCHEMA = obj(protocolMin=integer(1, 65535), protocolMax=integer(1, 65535),
    hookBuild=string(128), gameBuild=string(128), sessionId=OPAQUE,
    schemaHashes=obj(**{domain: string(64) for domain in DOMAIN_SCHEMAS}),
    limits=LIMIT_SCHEMA, capabilities=array(CAPABILITY_SCHEMA, len(DOMAIN_SCHEMAS)))
SNAPSHOT_SCHEMA = obj(protocol=integer(2, 2), hookBuild=string(128), gameBuild=string(128),
    sessionId=OPAQUE, characterId={"type": "nullable", "value": OPAQUE}, snapshotId=OPAQUE,
    generation=integer(1, 9223372036854775807), sequence=integer(1, 9223372036854775807),
    capturedAtMs=integer(-9223372036854775808, 9223372036854775807),
    freshForMs=integer(1, 2000), domain=string(64), data={"type": "object", "fields": {}})
