import json
from pathlib import Path
import shutil
import subprocess
import unittest

from backend.integration_protocol import schema_hashes, validate, MANIFEST_SCHEMA


ROOT = Path(__file__).resolve().parents[1]


class RelayContractTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("dotnet"), "C# relay verification requires .NET 10 SDK; exercised in live-protocol CI")
    def test_relay_discovery_matches_python_contract_and_advertises_no_live_readers(self):
        result = subprocess.run(["dotnet", "run", "--project", str(ROOT / "tests/relay/RelayTests.csproj"),
                                 "--verbosity", "quiet", "--", "--manifest"],
                                capture_output=True, text=True, timeout=180)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        manifest = json.loads(result.stdout.strip().splitlines()[-1])["result"]
        validate(manifest, MANIFEST_SCHEMA)
        self.assertEqual(manifest["schemaHashes"], schema_hashes())
        self.assertTrue(all(not cap["available"] for cap in manifest["capabilities"]))
