#!/usr/bin/env bash
# Runs the complete LiveWall test suite: C++ unit tests + Xvfb integration tests.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

if [ ! -x build/livewall ] || [ ! -x build/livewall_tests ]; then
  make compile
fi

echo "== C++ unit tests =="
./build/livewall_tests

echo
echo "== Engine / CLI integration tests (Xvfb) =="
python3 -u tests/test_engine.py

echo
echo "== UI / Editor integration tests (Xvfb) =="
python3 -u tests/test_ui.py

echo
echo "All LiveWall tests passed."
