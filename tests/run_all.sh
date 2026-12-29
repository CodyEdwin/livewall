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
echo "== Desktop icons integration tests (Xvfb) =="
if command -v dbus-run-session >/dev/null 2>&1; then
  dbus-run-session -- python3 -u tests/test_icons.py
else
  python3 -u tests/test_icons.py
fi

echo
echo "All LiveWall tests passed."
