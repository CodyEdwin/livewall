#!/usr/bin/env bash
# Install (or uninstall) LiveWall into a prefix. Default: ~/.local
#   ./install.sh [--prefix PREFIX] [--destdir DIR] [--uninstall]
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="${HOME}/.local"
DESTDIR=""
UNINSTALL=0

while [ $# -gt 0 ]; do
  case "$1" in
    --prefix)
      PREFIX="${2:?--prefix needs a value}"; shift 2 ;;
    --prefix=*)
      PREFIX="${1#--prefix=}"; shift ;;
    --destdir)
      DESTDIR="${2:?--destdir needs a value}"; shift 2 ;;
    --destdir=*)
      DESTDIR="${1#--destdir=}"; shift ;;
    --uninstall)
      UNINSTALL=1; shift ;;
    -h|--help)
      sed -n '2,4p' "$0"; exit 0 ;;
    *)
      echo "install.sh: unknown option $1" >&2; exit 2 ;;
  esac
done

BINDIR="${DESTDIR}${PREFIX}/bin"
DATADIR="${DESTDIR}${PREFIX}/share/livewall"
APPDIR="${DESTDIR}${PREFIX}/share/applications"
ICONDIR="${DESTDIR}${PREFIX}/share/icons/hicolor/scalable/apps"

if [ "$UNINSTALL" = "1" ]; then
  rm -f "${BINDIR}/livewall"
  rm -f "${APPDIR}/livewall.desktop"
  rm -f "${ICONDIR}/livewall.svg"
  rm -rf "${DATADIR}"
  echo "LiveWall uninstalled from ${DESTDIR}${PREFIX} (user wallpapers and settings were kept)."
  exit 0
fi

if [ ! -x "${ROOT}/build/livewall" ]; then
  echo "Building LiveWall..."
  make -C "${ROOT}" compile
fi

install -d "${BINDIR}" "${DATADIR}" "${DATADIR}/docs" "${APPDIR}" "${ICONDIR}"
install -m 0755 "${ROOT}/build/livewall" "${BINDIR}/livewall"

# Built-in wallpapers (replace any previous copy so upgrades stay consistent).
rm -rf "${DATADIR}/wallpapers"
cp -R "${ROOT}/data/wallpapers" "${DATADIR}/wallpapers"
install -m 0644 "${ROOT}/data/runtime.js" "${DATADIR}/runtime.js"
install -m 0644 "${ROOT}/data/style.css" "${DATADIR}/style.css"
install -m 0644 "${ROOT}/README.md" "${DATADIR}/docs/README.md"
install -m 0644 "${ROOT}/CHANGELOG.md" "${DATADIR}/docs/CHANGELOG.md"
install -m 0644 "${ROOT}/LICENSE" "${DATADIR}/docs/LICENSE"
install -m 0644 "${ROOT}/VERSION" "${DATADIR}/docs/VERSION"
install -m 0644 "${ROOT}/assets/livewall.svg" "${ICONDIR}/livewall.svg"
install -m 0644 "${ROOT}/data/livewall.desktop" "${APPDIR}/livewall.desktop"

echo "Installed LiveWall $(cat "${ROOT}/VERSION") into ${DESTDIR}${PREFIX}"
echo "  binary:     ${BINDIR}/livewall"
echo "  wallpapers: ${DATADIR}/wallpapers"
echo "  desktop:    ${APPDIR}/livewall.desktop"
if [ -z "${DESTDIR}" ]; then
  case ":${PATH}:" in
    *":${PREFIX}/bin:"*) ;;
    *) echo "Note: ${PREFIX}/bin is not in PATH. Add it or run ${BINDIR}/livewall directly." ;;
  esac
  echo "Run 'livewall ui' to open the wallpaper browser."
fi
