#!/usr/bin/env python3
import json
import hashlib
import sys
from pathlib import Path


source = json.loads(Path(sys.argv[1]).read_text())
installer, bridge = Path(sys.argv[3]), Path(sys.argv[4])
version = source["itemAssistantVersion"]
release_tag = sys.argv[7]
payload = {
    "schemaVersion": 1,
    "repository": "lbr88-labs/decky-grim-dawn-item-assistant",
    "releaseTag": release_tag,
    "sequence": int(sys.argv[8]),
    "releaseId": release_tag,
    "minimumUpdaterVersion": 1,
    "itemAssistantVersion": version,
    "sourceCommit": source["sourceCommit"],
    "originalDllSha256": source["originalDllSha256"],
    "patchedDllSha256": hashlib.sha256(__import__("zipfile").ZipFile(bridge).read("IAGrim.dll")).hexdigest(),
    "bridgeProtocol": 1,
    "rollback": "safe",
    "artifacts": [
        {"name": "installer", "url": sys.argv[5], "size": installer.stat().st_size,
         "sha256": hashlib.sha256(installer.read_bytes()).hexdigest()},
        {"name": "bridge", "url": sys.argv[6], "size": bridge.stat().st_size,
         "sha256": hashlib.sha256(bridge.read_bytes()).hexdigest()},
    ],
}
Path(sys.argv[2]).write_text(json.dumps(payload, sort_keys=True, separators=(",", ":")) + "\n")
