#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
if [[ $# -ne 2 ]]; then
    echo "Usage: $0 SOURCE_ROOT OUTPUT_DIR" >&2
    exit 2
fi
python3 "${repo_root}/scripts/verify_hook_artifact.py" source "$1"
if [[ -e "$2" ]]; then
    echo "Output directory must not exist: $2" >&2
    exit 2
fi
if ! command -v pwsh >/dev/null || ! command -v cygpath >/dev/null; then
    echo "Requires isolated Windows native build host with PowerShell and Git Bash" >&2
    exit 3
fi
pwsh -NoProfile -File "$(cygpath -w "${repo_root}/scripts/build-hook-source.ps1")" \
    -SourceRoot "$(cygpath -wa "$1")" -OutputDir "$(cygpath -wa "$2")"
python3 "${repo_root}/scripts/verify_hook_artifact.py" artifact \
    "$2/ItemAssistantHook_x64.dll" "$2/pe-evidence.json"
python3 "${repo_root}/scripts/verify_hook_artifact.py" closure \
    "$2/ItemAssistantHook_x64.dll" "${SYSTEMROOT}/System32" "$2/dependency-closure.json"
