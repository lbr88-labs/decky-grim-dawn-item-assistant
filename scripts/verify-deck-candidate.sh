#!/usr/bin/env bash
set -euo pipefail
release_tag="${1:?release tag required}"
candidate_dir="${2:?candidate directory required}"
integration_repo="${3:?integration repository required}"

test -f "$candidate_dir/GDItemAssistant.exe"
test -f "$candidate_dir/iagd-decky-bridge.zip"
test -x "$integration_repo/scripts/verify-deck-candidate.sh"
python3 -m unittest discover -s "$integration_repo/tests" -v
"$integration_repo/scripts/verify-deck-candidate.sh" "$release_tag" "$candidate_dir"
