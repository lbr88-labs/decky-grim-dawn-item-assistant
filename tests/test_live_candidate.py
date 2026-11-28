import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
import zipfile
ROOT=Path(__file__).resolve().parents[1]
class CandidateTests(unittest.TestCase):
    def test_candidate_contains_only_fixed_artifacts_and_hash_bound_runtime_requirements(self):
        self.assertTrue((ROOT/'scripts/package-live-candidate.py').exists(),'live runtime candidate packager is absent')
        spec=importlib.util.spec_from_file_location('candidate',ROOT/'scripts/package-live-candidate.py')
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);evidence=root/'evidence';evidence.mkdir();bridge=root/'IAGrim.dll';bridge.write_bytes(b'relay')
            (evidence/'ItemAssistantHook_x64.dll').write_bytes(b'hook')
            (evidence/'InventoryActions.dll').write_bytes(b'action-module')
            (evidence/'pe-evidence.json').write_text(json.dumps({'sha256':hashlib.sha256(b'hook').hexdigest(),'machine':'0x8664'}))
            (evidence/'dependency-closure.json').write_text(json.dumps({'nodes':{'vcruntime140_1.dll':{'kind':'msvc-runtime','sha256':'a'*64}}}))
            output=root/'candidate.zip';module.package(evidence,bridge,output)
            with zipfile.ZipFile(output) as archive:
                self.assertEqual(set(archive.namelist()),{'ItemAssistantHook_x64.dll','IAGrim.dll','modules/InventoryActions.dll','candidate.json','RUNTIME-TEST.md'})
                manifest=json.loads(archive.read('candidate.json'))
                self.assertEqual(manifest['files']['IAGrim.dll'],hashlib.sha256(b'relay').hexdigest())
                self.assertEqual(manifest['gameBuild'],'steam-219990-playtest-26655545')
                self.assertFalse(manifest['runtimeQualified'])
                self.assertEqual(manifest['dependencyClosure']['nodes']['vcruntime140_1.dll']['sha256'],'a'*64)
            (evidence/'ItemAssistantHook_x64.dll').write_bytes(b'changed')
            with self.assertRaises(ValueError):module.package(evidence,bridge,root/'bad.zip')
            self.assertFalse((root/'bad.zip').exists())
