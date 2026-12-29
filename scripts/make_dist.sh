#!/usr/bin/env bash
# Build a source distribution tarball in dist/ and print its SHA-256.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
VERSION="$(cat VERSION)"
NAME="livewall-${VERSION}"
OUT="${ROOT}/dist"
STAGE="${OUT}/${NAME}"

rm -rf "${STAGE}" "${OUT}/${NAME}.tar.gz" "${OUT}/${NAME}.tar.gz.sha256"
mkdir -p "${STAGE}" "${OUT}"

for item in README.md CHANGELOG.md LICENSE VERSION Makefile install.sh docs src data scripts tests assets; do
  if [ -e "${item}" ]; then
    cp -R "${item}" "${STAGE}/"
  fi
done

# Do not ship build outputs, caches, generated headers or test artifacts.
rm -rf "${STAGE}/build" "${STAGE}/dist" "${STAGE}/tests/artifacts" "${STAGE}/src/generated/assets.inc"
find "${STAGE}" -type d -name "__pycache__" -prune -exec rm -rf {} +
find "${STAGE}" -type f -name "*.pyc" -delete

tar -czf "${OUT}/${NAME}.tar.gz" -C "${OUT}" "${NAME}"
rm -rf "${STAGE}"
( cd "${OUT}" && sha256sum "${NAME}.tar.gz" > "${NAME}.tar.gz.sha256" )
echo "Created ${OUT}/${NAME}.tar.gz"
cat "${OUT}/${NAME}.tar.gz.sha256"
