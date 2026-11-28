#!/usr/bin/env python3
"""Package a qualified-build candidate; never installs, launches or injects it."""
import hashlib
import json
from pathlib import Path
import sys
import zipfile

ROOT=Path(__file__).resolve().parents[1]
GAME='steam-219990-playtest-26655545'

def package(evidence,bridge,output):
    evidence,bridge,output=Path(evidence),Path(bridge),Path(output)
    if output.exists():raise ValueError('Candidate output must not exist')
    files={'ItemAssistantHook_x64.dll':(evidence/'ItemAssistantHook_x64.dll').read_bytes(),'IAGrim.dll':bridge.read_bytes(),
        'modules/InventoryActions.dll':(evidence/'InventoryActions.dll').read_bytes()}
    if any(not data or len(data)>32*1024*1024 for data in files.values()):raise ValueError('Invalid candidate file bounds')
    inspection=json.loads((evidence/'pe-evidence.json').read_text())
    hashes={name:hashlib.sha256(data).hexdigest() for name,data in files.items()}
    if inspection.get('machine')!='0x8664' or inspection.get('sha256')!=hashes['ItemAssistantHook_x64.dll']:raise ValueError('Native PE evidence does not bind candidate')
    manifest={'protocol':2,'hookBuild':'live-v2-reader-1','gameBuild':GAME,'runtimeQualified':False,
        'files':hashes,'gameDllSha256':'4e259d4f44d11b25086a975881f2a02c16b76c079a4cb3a3496b69b3bc7aa6f3',
        'engineDllSha256':'b0881e4e2f7bc689871cca2310adb589b35731972412561fe59d05b1cf20b63c',
        'upstream':json.loads((ROOT/'bridge/upstream.json').read_text()),
        'dependencyClosure':json.loads((evidence/'dependency-closure.json').read_text()),
        'capabilities':['context','inventory'],'unavailable':['character','equipment','vendor'],
        'optIn':['GDIA_LIVE_CONTEXT_PROBE=1','GDIA_LIVE_INTEGRATION_ROOT=<private integration-v2 Windows path>']}
    files['candidate.json']=(json.dumps(manifest,indent=2,sort_keys=True)+'\n').encode()
    files['RUNTIME-TEST.md']=(ROOT/'docs/live-inventory-runtime-test.md').read_bytes()
    with zipfile.ZipFile(output,'x',compression=zipfile.ZIP_DEFLATED) as archive:
        for name,data in files.items():archive.writestr(name,data)
    return {'candidate':str(output),'sha256':hashlib.sha256(output.read_bytes()).hexdigest(),'runtimeQualified':False}

if __name__=='__main__':print(json.dumps(package(*sys.argv[1:])))
