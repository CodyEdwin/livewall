#!/usr/bin/env bash
# Quick smoke check: unit tests, CLI help/version, built-in library listing.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

if [ ! -x build/livewall ] || [ ! -x build/livewall_tests ]; then
  make compile
fi

echo "== LiveWall smoke test =="
./build/livewall version
./build/livewall help >/dev/null
./build/livewall_tests >/dev/null
COUNT="$(./build/livewall list | grep -c '"builtin" : true')"
if [ "$COUNT" -lt 7 ]; then
  echo "expected at least 7 built-in wallpapers, found $COUNT" >&2
  exit 1
fi
echo "Built-in wallpapers available: $COUNT"
echo "Smoke test passed."
