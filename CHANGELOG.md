# Changelog

All notable changes to LiveWall are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/) and
[Semantic Versioning](https://semver.org/).

## [0.1.0] - 2026-12-29

First public release: a modular C++17 live wallpaper engine, browser, editor and
CLI for Linux/X11 desktops (developed and tested on XFCE).

### Added

- **Live wallpaper engine** on GTK3 + WebKit2GTK: one borderless desktop window
  per monitor with WebKit rendering, static thumbnail overlay and native or
  static pause/stop behaviour.
- **Wallpaper types**: video (mp4/webm/mkv/mov/avi/...), images and animated
  GIF/WebP, local HTML/Canvas/WebGL web wallpapers and interactive 2D scenes.
  Video playback includes a watchdog that reloads the renderer if the WebKit
  media pipeline stalls before starting.
- **Scene runtime** (`data/runtime.js`): 1920x1080 logical canvas scaled to
  cover any aspect ratio, image/text/shape/particles/clock layers, procedural
  animations (float, sway, pulse, spin, orbit), mouse parallax, click ripples,
  `$setting` bindings, clock/date tokens, debug API.
- **Built-in wallpapers** (MIT, original): Aurora Drift and Starlight Clock
  (interactive scenes), Matrix Rain (Canvas), Nebula Shader (WebGL fragment
  shader with Canvas fallback), Minimal Clock (HTML/Canvas), Chromatic Tide
  (looping H.264 video) and Orbital Loop (animated GIF).
- **Wallpaper browser UI**: dark GTK3 interface with Installed, Playlists,
  Editor, Share & Import and Settings tabs; search and type filters; card grid
  with real previews; live WebKit preview; per-wallpaper colour/range/bool/
  select/text controls applied live; monitor selector + Apply; Edit Scene copy;
  Export and Delete; drag & drop import; live "Now playing" header and global
  pause button.
- **Playlists**: create/edit/delete, ordered item editor, interval, shuffle
  (never repeats the current wallpaper immediately), per-monitor playback,
  next/previous commands and persistence across engine restarts.
- **Multi-monitor**: per-monitor assignment, geometry and playlists using
  Gdk/XRandR monitors; optional `--layout FILE` override for deterministic
  testing, hotplug refresh.
- **Auto-pause**: fullscreen apps/games, any application window, or never;
  pause (freeze frame) or stop (destroy renderer, show static preview) actions;
  manual pause/resume; Wnck-based fullscreen/active window detection.
- **Screensaver mode**: idle timeout via XScreenSaver extension, manual toggle,
  keep-above full-monitor windows cycling the chosen playlist, exits on any
  input, disabled-by-default setting.
- **Scene editor**: layer list with reorder/duplicate/delete, live preview via
  the real runtime, property editors for all five layer types, background and
  animation, image asset copying, settings preservation when editing a copy,
  WebKit snapshot thumbnails, save into the library.
- **Sharing**: `.livewall` zip packages via libarchive with strict validation
  (path traversal/zip-slip, symlinks, duplicates, encryption, file count and
  size limits), import of files/folders/packages, export of any wallpaper,
  round-trip safe; local-only replacement for Workshop sharing.
- **Daemon & CLI**: detached engine daemon with a JSON-lines Unix socket IPC,
  auto-spawn on demand, `livewall` commands for status, list, apply,
  next/prev, pause/resume, screensaver, import/export/remove, playlist
  management, settings, scene save, autostart and quit.
- **Settings**: pause mode/action, screensaver enable/timeout/playlist,
  hardware acceleration, mute video, frame-rate limit (15/30/60) and XDG
  autostart at desktop login.
- **Packaging & docs**: Makefile (compile, test, smoke, dist, install,
  uninstall), `install.sh` with `--prefix`/`--destdir`/`--uninstall`, PKGBUILD,
  desktop entry, scalable icon, README, CHANGELOG and MIT license.
- **Tests**: 24 C++ unit tests (758 checks) and Xvfb integration suites for
  engine/CLI (rendering all built-ins, pause/stop, multi-monitor, playlists,
  screensaver, library security, auto-spawn) and UI/editor (tabs, clicks,
  per-wallpaper settings, import/export, editor save + edit-copy with images).

### Security

- Package extraction rejects absolute paths, `..` traversal, backslash
  traversal, symlink entries, encrypted archives, duplicate entries and
  exceeding size/file limits.
- Scenes, project metadata, settings and playlists are validated and clamped.
- Web wallpapers run in an ephemeral WebKit context; popups, permission
  requests and post-load navigation are blocked.
- Built-in wallpapers and app wallpapers cannot be deleted (application
  wallpapers are intentionally unsupported, matching upstream's security
  removal of that feature).

### Known limitations

- X11 only (XFCE is the tested desktop); Steam Workshop/Valve assets, the
  Android companion app, Windows-only Chroma/iCUE integrations and a full 3D
  model/animation editor are not part of this release.
- The desktop overlay covers xfdesktop icons while wallpapers are running.
- WebKitGTK 2.54 does not expose console-message signals to C; JavaScript
  errors are captured in-page and reported through the debug API instead.
