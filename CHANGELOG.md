# Changelog

All notable changes to LiveWall are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/) and
[Semantic Versioning](https://semver.org/).

## [0.3.0] - 2026-12-30

### Changed

- **Solar System 3D** — the Solar System built-in is now a fully 3D WebGL orrery:
  - Instanced sphere rendering (Sun, nine planets, 14 moons in one GPU draw call) with a procedural
    surface shader: rock/crater textures, polar caps, gas-giant bands and storms (including Jupiter's
    Great Red Spot), Earth continents with oceans, clouds, ocean specular glint and night-side city
    lights, ice-giant subtle bands, Fresnel atmosphere rims, Sun plasma animation and additive corona
    glow, starfield and Milky Way band.
  - Saturn rings with radial banding, Cassini gap and real planet shadow cast onto the rings.
  - GPU-animated asteroid belt and **Kuiper belt** (3,600 icy bodies from 30–50 AU, inclined and
    differentially rotating beyond Neptune/Pluto), both animated in the vertex shader.
  - Interactive 3D camera: drag to orbit, scroll to zoom, click any planet or the Sun to follow it,
    Escape or clicking empty space to return to the overview; auto-rotate toggle; labels with
    collision avoidance, hover ring and info card.
  - Symplectic N-body Newtonian gravity runs in real 3D (real masses, orbital elements, inclinations
    and eccentricities); 14 moons orbit with axial tilts (Uranus' moons vertically, Triton
    retrograde).
  - Settings now include all previous 8 keys plus **Kuiper Belt** show/hide, **Kuiper Belt Density**
    and **Auto-Rotate Camera** (11 total, displayed in the scrollable detail panel).
  - Adaptive internal render resolution keeps software WebGL responsive; instanced draw calls and a
    batched orbit-line buffer reduce per-frame cost.

### Tests

- Engine test updated for Solar System 3D: WebGL renderer, instanced sphere path, N-body bodies/moons,
  3,600 Kuiper belt particles, asteroid count, live application of all 11 settings, clamping and
  camera drag/zoom interaction. Preview screenshot and docs updated.

## [0.2.1] - 2026-12-29

Bug fixes, memory reductions, a lightweight clock wallpaper and an interactive Solar System.

### Added

- **Simple Clock** built-in wallpaper: clock-only DOM page (big time + date on a plain dark
  background) that updates once per second with no canvas, WebGL, images or animation loops;
  settings for text accent, seconds, 24-hour clock and date.
- **Solar System** built-in wallpaper: symplectic N-body Newtonian gravity in AU/years with real
  planetary masses and orbital elements (Sun, Mercury–Neptune, Pluto) plus 14 moons, Saturn's rings,
  asteroid belt, starfield, glowing Sun, orbit paths, hover planet info and optional labels.
  Settings: Simulation Speed, Gravity Strength, Planet Size, Orbit Spacing (compact log scale /
  wide / realistic), Show Moons, Show Orbit Paths, Show Planet Labels, Asteroid Belt.

### Fixed

- **Wallpaper detail/settings panel now scrolls** for wallpapers with many settings (Nebula Shader,
  Solar System) instead of pushing the UI window past the screen height; the window stays compact
  (1180×690) and Apply/Export/Edit/Delete remain pinned at the bottom.
- **Desktop icons respect XFCE panels/taskbars**: the icon grid adds EWMH `_NET_WORKAREA` insets
  (top/left/right/bottom), refreshes when panels appear or change, and never starts underneath a
  top panel.
- **Memory reductions across the app**:
  - In software mode (`hardware_acceleration = false`) LiveWall keeps EGL on Mesa's software vendor
    and disables DMABUF/compositing, avoiding loading GPU-vendor EGL/compiler libraries (about
    100 MB PSS per process on NVIDIA systems).
  - WebKit context uses document-viewer cache model, bounded memory-pressure settings, and disables
    page cache, local storage, offline cache, WebAudio/media stack for non-media wallpapers, WebRTC,
    encrypted media and capture devices.
  - UI releases hidden tab WebKit previews (library preview when leaving Installed, editor preview
    when leaving Editor) and reloads them on return.
  - Entering the screensaver now stops/destroys normal wallpaper renderers instead of only pausing
    them, freeing their memory until the screensaver exits.
  - Wheel over a setting slider scrolls the settings panel instead of accidentally changing values.

### Tests

- Added Solar System engine test (N-body model, 10 bodies, 14 moons, time advancement, animation,
  all settings live-applied and clamping), Simple Clock builtin coverage, desktop icon top-panel inset
  test via `_NET_WORKAREA`, and UI detail scroll/window-size test.

## [0.2.0] - 2026-12-29

Desktop icons layer, Nebula Shader cursor vortex interaction and adjustable vortex settings.

### Added

- **Desktop icons (default on)** — `desktop_icons` setting in Settings, `livewall setting set
  desktop_icons true|false`, engine status (`desktop_icons`, `desktop_dir`, `desktop_item_count`).
  While enabled LiveWall cleanly quits a running xfdesktop and restores it on engine stop or when the
  setting is turned off (no duplicate xfdesktop processes; a late-starting xfdesktop is also replaced).
- **Desktop icon layer** rendered above every wallpaper kind (scene, video, animated GIF/image, Canvas,
  WebGL and generic HTML): reads the XDG Desktop directory (`XDG_DESKTOP_DIR` / `user-dirs.dirs` /
  `xdg-user-dir` / `~/Desktop`), lists non-hidden files/folders sorted folders-first then name (capped
  at 200), and appends **Home** and **Trash** pseudo-items. Themed icons resolve through GIO content
  types and GtkIconTheme with a cached Cairo-rendered PNG fallback; labels use two-line ellipsis.
- **Desktop interactions**: single-click selection and hover highlight; double-click/Enter/Open
  launches items through `xdg-open` (folder, file, `.desktop`, Home and `trash:///` targets); right-click
  context menu (Open, Rename, Move to Trash, New Folder, Refresh, with item-appropriate entries);
  keyboard F2 rename, Delete move-to-trash, Enter open, Escape close/clear; native GTK Rename and New
  Folder dialogs; safe rename validation (rejects empty, `/`, `.`, `..`, control chars, existing
  targets); unique new-folder naming; GIO `g_file_trash` with a freedesktop home-trash fallback for
  system-internal mounts; and live `GFileMonitor` directory updates. Context menus and selection survive
  background directory refreshes.
- **Desktop drag-and-drop** — dropping files or folders (real `text/uri-list` Xdnd) onto the desktop
  window copies them into the Desktop directory recursively, preserves unique names (never overwrites
  existing items), rejects copying a folder that contains the Desktop, and refreshes the icon layer.
- **Nebula Shader cursor vortex** — the WebGL fragment shader now bends space into a spinning vortex
  centred on the pointer (radial falloff, twist, inward pull and vortex glow) in addition to parallax,
  with the Canvas 2D fallback drawing pointer-centred glow and spiral rings. New per-wallpaper settings:
  Vortex Swirl Strength (0–3), Vortex Radius (0.08–0.6), Vortex Spin Speed (0–2), Mouse Parallax
  (0–1), alongside Flow Speed and Accent Color; pointer position is tracked and debug-reported.

### Changed

- Desktop wallpaper windows accept `text/uri-list` drops on both the WebKit view and the window (static
  preview) surfaces; the icon overlay only captures pointer events on icons/menu so empty-desktop mouse
  input, clicks and ripples still reach the wallpaper underneath.
- The Settings page includes the desktop icons switch with concise help text so the window layout stays
  compact.
- Status JSON includes desktop icon details; window debug JSON now includes a `desktopIcons` snapshot.
- Extended test harness with a per-sandbox `XDG_DESKTOP_DIR`, a private D-Bus run session for xfdesktop
  tests, and a GTK drag-source helper.

### Tests

- 33 C++ unit tests (917 checks), including 9 new desktop-icon tests for scanning/sorting/hidden items/
  symlinks/caps/payload JSON, icon resolution fallback and `.desktop` icons, rename validation, trash,
  unique new folders, import copying, open targets/messages and XDG Desktop directory resolution.
- Engine/CLI Xvfb suite (6 tests, including Nebula Shader vortex uniforms, pointer tracking, settings,
  clamping and animation), UI/editor suite (6 tests, including the Settings desktop-icons switch),
  and a new desktop-icons Xvfb suite (4 tests: icons rendered/animated over all wallpaper kinds,
  selection/hover/wallpaper mouse interaction, context menus/native dialogs/keyboard/monitor/refresh,
  real Xdnd drag-and-drop copy, and real xfdesktop quit/restore/toggle with no duplicates).

### Security

- Desktop actions only operate on items directly inside the configured Desktop directory; special
  Home/Trash items cannot be renamed or trashed; import refuses self-containing folders and missing
  sources; symlinks in dropped folders are copied as symlinks rather than followed.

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
