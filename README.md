# LiveWall

**Live desktop wallpapers for Linux/X11 — a Wallpaper Engine-style app written in modular C++17.**

LiveWall brings animated desktop backgrounds to XFCE and other X11 desktops: play videos, GIFs and web
pages behind your windows, run interactive 2D scenes with mouse parallax, keep a full desktop icon
layer above the wallpaper, build your own scene in a live editor, organize wallpapers into timed
playlists per monitor, let everything auto-pause for fullscreen games, and share wallpapers as
portable `.livewall` packages.

It is an original, clean-room implementation inspired by Wallpaper Engine's feature set (Steam app
431960). It uses no Valve code, assets or services.

![Installed wallpapers browser](docs/screenshots/ui_library.png)

| Live scene preview + settings | Scene editor |
| --- | --- |
| ![Per-wallpaper settings](docs/screenshots/ui_library_settings.png) | ![Scene editor](docs/screenshots/ui_editor_save.png) |
| **Playlists** | **Settings** |
| ![Playlists](docs/screenshots/ui_playlists.png) | ![Settings](docs/screenshots/ui_settings.png) |
| **Desktop icons** | **Nebula cursor vortex** |
| ![Desktop icons](docs/screenshots/desktop_icons.png) | ![Nebula Shader vortex](docs/screenshots/nebula_swirl_mouse.png) |
| **Solar System 3D** | **Simple Clock** |
| ![Solar System 3D](docs/screenshots/solar_system.png) | LiveWall's built-in low-memory clock-only wallpaper |

## Features

- **Four wallpaper kinds, one renderer**
  - **Video** — mp4, webm, mkv, mov, m4v, avi, wmv, flv (H.264 sample included). A
    media watchdog reloads the renderer if the WebKit/GStreamer pipeline stalls before playback starts.
  - **Images** — png, jpg, gif, webp, bmp, apng, avif, including animated GIFs.
  - **Web** — local HTML/JS/CSS wallpapers with DOM, Canvas 2D or real-time WebGL. Nebula Shader uses
    a fragment shader that twists the nebula into a spinning vortex under the cursor (with a Canvas 2D
    fallback), Solar System 3D is a fully 3D WebGL orrery (procedural shader planets, instanced
    spheres, camera orbit/zoom/follow, asteroid + Kuiper belts), and Simple Clock is a tiny DOM-only
    clock for the lowest possible memory/CPU footprint.
  - **Scenes** — a JSON scene format rendered by the built-in Canvas runtime: image, text, shape,
    particle and clock layers, float/sway/pulse/spin/orbit animations, mouse parallax, click ripples,
    `{hm}`/`{date}`/`{ampm}` tokens and `$setting` bindings for user-customizable colors/speeds.
- **Desktop windows that stay behind your apps** on every monitor, with static preview overlay while
  loading, paused or stopped.
- **Desktop icons** — with `desktop_icons` enabled (the default) LiveWall cleanly quits xfdesktop while
  running and restores it on exit or when the setting is turned off. The icon grid is padded using the
  EWMH `_NET_WORKAREA` so XFCE panels/taskbars (top, bottom or side) never cover the first row/column,
  and updates live if a panel appears or moves. A DOM icon layer rendered above
  every wallpaper kind lists visible files and folders from the XDG Desktop directory (detected via
  `XDG_DESKTOP_DIR`, `user-dirs.dirs`/`xdg-user-dir`, then `~/Desktop`) plus **Home** and **Trash**
  pseudo-items, sorted folders-first with themed GIO/GtkIconTheme icons and a built-in bitmap fallback.
  Supports click selection, double-click / Enter to open (`xdg-open`), right-click context menu
  (Open, Rename, Move to Trash, New Folder, Refresh), F2/Delete/Enter/Escape shortcuts, native Rename
  and New Folder dialogs, safe move-to-trash, drag-and-drop of files/folders onto the desktop (copied
  with unique names, never overwriting), and live `GFileMonitor` updates. Empty-desktop mouse input
  still reaches the wallpaper, so parallax, ripples and interactive HTML pages keep working.
- **Wallpaper browser** — dark GTK3 1180×690 UI with live WebKit preview, search, type filters, real
  thumbnails, per-wallpaper controls (color picker + hex entry, sliders, switches, selects, text) in a
  scrollable detail panel so wallpapers with many settings (Nebula, Solar System) never enlarge the
  window, monitor selector and one-click Apply. Inactive-tab previews are unloaded to save UI memory.
- **Playlists** — ordered items, rotation interval, shuffle without immediate repeats, per-monitor
  playback, next/previous, and persistence across engine restarts. Two default playlists are seeded:
  *Default Mix* and *Screensaver*.
- **Multi-monitor** — one window per monitor with independent wallpaper, settings and playlist.
- **Auto pause / stop** — detect fullscreen apps and games (Wnck + geometry fallback for borderless
  fullscreen), or pause whenever any application window is focused; choose **Pause** (freeze frame) or
  **Stop** (destroy the WebKit renderer and show the static preview to save resources).
- **Screensaver mode** — optional idle timer (XScreenSaver extension), full-monitor keep-above windows
  cycling a chosen playlist, exits on any mouse/keyboard input, also triggerable with
  `livewall screensaver`.
- **Scene editor** — add/remove/reorder/duplicate layers, edit every property live through the same
  runtime used on the desktop, choose images (copied into the package), preserve the wallpaper's
  settings when editing a copy, capture a WebKit snapshot as the thumbnail, and save straight into the
  library.
- **Sharing** — export any wallpaper to a self-contained `.livewall` zip, import files, web folders,
  project folders or packages via file chooser or drag-and-drop. Extraction is hardened against
  zip-slip/traversal, symlinks, duplicates, encryption and archive bombs.
- **CLI + daemon** — the engine runs in the background and is controlled over a JSON-lines Unix
  socket; `livewall` auto-spawns it when needed. Scriptable commands cover everything the UI does
  (except the interactive editor, which also has `livewall scene save`).
- **Settings** — show desktop icons, hardware acceleration, mute video, frame-rate limit (15/30/60),
  auto-pause behavior, screensaver timeout/playlist, and autostart at desktop login (writes an XDG
  autostart entry).
- **Original built-ins** — 9 wallpapers, all MIT licensed and generated procedurally or with ffmpeg:

| Built-in | Type | Highlights |
| --- | --- | --- |
| Aurora Drift | scene | SVG ribbons, stars, pulsing moon ring, parallax + click ripples |
| Starlight Clock | scene | Analog + digital clock, star field, peaks, accent/speed settings |
| Matrix Rain | web | Canvas 2D glyph rain with pointer spotlight, color + speed settings |
| Nebula Shader | web | WebGL fractal plasma with cursor-centred vortex; swirl strength/radius/spin, parallax, flow speed + accent colour settings |
| Solar System 3D | web | Fully 3D WebGL orrery: symplectic N-body Newtonian gravity with real masses/elements, Sun + nine planets + 14 moons, procedural shader surfaces (gas bands, Great Red Spot, Earth continents/clouds/glint/night lights, polar caps, atmospheres, sun plasma), Saturn rings with planet shadow, GPU asteroid belt + Kuiper belt (3,600 icy bodies beyond Neptune), starfield/Milky Way; drag to orbit, scroll to zoom, click a planet to follow; 11 settings (speed, gravity, planet size, spacing, moons, orbits, labels, asteroid belt, Kuiper belt, Kuiper density, auto-rotate) |
| Simple Clock | web | Low-memory clock-only wallpaper: big digital time/date, DOM updates once per second, no canvas/WebGL/images/animations; accent, seconds, 24h and date settings |
| Minimal Clock | web | Frosted glass clock, animated blobs, 12/24h, seconds, accent settings |
| Chromatic Tide | video | 1280x720 looping H.264 gradient video |
| Orbital Loop | image | Animated GIF gradient loop |

## Requirements

LiveWall targets X11 desktops, with XFCE as the primary tested environment. Everything is built from
source with `g++` and `pkg-config`; there are no Python/Node/Rust runtime dependencies. Python 3 is
only used for build/test helper scripts.

Arch Linux packages (the development machine):

```bash
sudo pacman -S --needed base-devel pkgconf gcc gtk3 webkit2gtk-4.1 json-glib libarchive \
  libwnck3 libxss xorg-x11 xorg-xrandr gdk-pixbuf2 cairo ffmpeg python
# Test-only extras:
sudo pacman -S --needed xvfb-run xorg-server-xvfb xfwm4 xdotool
```

On other distributions install the equivalent development packages for GTK 3, WebKit2GTK 4.1,
json-glib, libarchive, libwnck, XScreenSaver, X11, GdkPixbuf and Cairo.

## Build, install, run

```bash
make compile          # builds build/livewall (CLI + daemon + UI) and build/livewall_tests
make test             # C++ unit tests + Xvfb engine/CLI, UI/editor and desktop-icon integration tests
make smoke            # quick CLI/unit smoke check
./install.sh          # installs into ~/.local (use --prefix /usr/local or --prefix /usr for system-wide)
livewall ui           # open the wallpaper browser (starts the engine daemon automatically)
```

`install.sh` supports `--prefix PATH`, `--destdir DIR` (packaging) and `--uninstall`. `make dist`
creates `dist/livewall-0.3.0.tar.gz` (with a `.sha256` checksum). The repository's `PKGBUILD`
packages that release tarball for Arch (`makepkg` alongside the downloaded tarball).

The engine keeps running when the browser window is closed. Use the tray-less CLI or reopen the UI:

```bash
livewall status          # JSON status: monitors, assignments, windows, debug info
livewall ui
livewall quit
```

## Using the app

- **Installed** — pick a wallpaper card to see a live preview and edit its settings, choose a monitor
  (or *All monitors*) and press **Apply Wallpaper**. Scenes also offer **Edit Scene** (loads a copy
  into the editor); installed user wallpapers can be deleted; everything can be exported.
- **Playlists** — create a playlist, add wallpapers, reorder them, set the rotation interval, shuffle
  and save, then **Play on Monitor**. Use `livewall next` / `livewall prev` (or bind them to keyboard
  shortcuts in XFCE) to skip through the active playlist.
- **Editor** — click a layer to edit its properties. Image layers open a file chooser and copy the
  image into the wallpaper package. **Save Scene to Library** snapshots the preview as thumbnail and
  creates a new user wallpaper; it appears immediately in *Installed*.
- **Share & Import** — import files/folders or drag-and-drop them anywhere onto the window; export any
  wallpaper as `.livewall`.
- **Settings** — changes apply immediately; hardware acceleration / FPS changes recreate wallpaper
  windows, which briefly reloads them.

### Command line

```text
livewall ui                                  Open the browser (auto-starts the engine)
livewall status                              Engine state as JSON (monitors, assignments, windows, debug info)
livewall list [--type TYPE] [QUERY]          Library listing as JSON
livewall apply <id> [--monitor M|all]        Apply wallpaper to one monitor (default: primary) or all
livewall next [--monitor M|all]              Next playlist/wallpaper
livewall prev [--monitor M|all]              Previous playlist/wallpaper
livewall pause | resume                      Pause/resume all wallpapers
livewall screensaver [on|off|toggle]         Enter/leave screensaver mode
livewall import <path> [--title T]           Import video/image/GIF/HTML/folder/.livewall
livewall export <id> <dest>                  Export wallpaper as .livewall
livewall remove <id>                         Delete a user wallpaper
livewall playlist list|show|create|set|delete|play ...
livewall setting get | setting set <key> <value>
livewall set-wallpaper-setting <id> <key> <value>
livewall scene save --title T --scene FILE [--thumbnail FILE] [--asset rel=path]...
livewall autostart enable|disable|status
livewall run [--layout FILE]                 Run the engine in the foreground (debugging/tests)
livewall ping | quit | version | help
```

All responses are JSON. Example:

```bash
livewall apply aurora-drift
livewall set-wallpaper-setting aurora-drift accent '#ff3366'
livewall playlist create night --interval 60 --shuffle --items aurora-drift,starlight-clock,nebula-shader
livewall playlist play night --monitor HDMI-1
livewall setting set screensaver_enabled true
livewall setting set screensaver_timeout 300
livewall setting set desktop_icons false         # restore xfdesktop icons manually
livewall set-wallpaper-setting nebula-shader swirl_strength 2.0
livewall set-wallpaper-setting nebula-shader swirl_radius 0.35
```

Monitor identifiers are stable connector names such as `DVI-I-1` or `HDMI-A-0` (from
`livewall status`). The primary monitor is used when `--monitor` is omitted.

## Wallpaper packages

A wallpaper is a directory with `project.json` plus its assets; built-ins live in
`data/wallpapers/`, imported/edited wallpapers in `$XDG_DATA_HOME/livewall/wallpapers/<id>/`
(usually `~/.local/share/livewall/wallpapers`).

```json
{
  "id": "my-scene",
  "title": "My Scene",
  "type": "scene",
  "entry": "scene.json",
  "thumbnail": "preview.png",
  "author": "You",
  "description": "Shown in the browser",
  "tags": ["night", "chill"],
  "version": 1,
  "resolution": "1920x1080",
  "settings": [
    {"key": "accent", "type": "color", "label": "Accent", "default": "#a78bfa"},
    {"key": "speed", "type": "range", "label": "Speed", "min": 0.2, "max": 2.5, "step": 0.05, "default": 1}
  ]
}
```

Supported `type` values and `entry` files:

- `scene` — JSON scene rendered by the runtime (see below).
- `video` — video file (mp4/webm/mkv/mov/...); exported Workshop-style packages should use mp4.
- `image` — static or animated image (GIF/WebP).
- `web` — HTML entry point (`index.html`); relative CSS/JS/assets work, and the page receives
  `window.LIVEWALL_SETTINGS` plus `window.livewall.on("pause"|"resume", fn)` hooks. Optional page hooks
  `window.__livewallSetPaused(bool)` and `window.__livewallDebug()` enable native freezing and debug
  reporting; otherwise LiveWall pauses generic pages by hiding the web view and showing the preview.

Setting types: `color` (`#rrggbb`), `range` (`min`, `max`, `step`), `bool`, `select`
(`options`: strings or `{value,label}` objects), `text` (`max_length`). In scenes, any string
property starting with `$` is resolved from the wallpaper's settings, e.g. `"color": "$accent"`;
a numeric `speed` setting scales all animations globally.

### Scene format

Scenes use a 1920x1080 logical canvas scaled to **cover** the monitor (other aspect ratios are
cropped like video wallpapers). Example:

```json
{
  "version": 1,
  "background": "#050816",
  "layers": [
    {"id": "sky", "name": "Sky", "type": "shape", "shape": "rect", "x": 960, "y": 540,
     "width": 1920, "height": 1080, "gradient": ["#050816", "#1e1b4b"], "gradientAngle": 150},
    {"id": "stars", "name": "Stars", "type": "particles", "x": 960, "y": 540, "width": 1920,
     "height": 1080, "count": 120, "colors": ["#ffffff", "$accent"], "size": 2.4, "speed": 6,
     "drift": 14, "direction": 90, "spread": 360, "twinkle": true, "blur": 5, "seed": 7},
    {"id": "clock", "name": "Clock", "type": "clock", "x": 1480, "y": 300, "width": 240,
     "height": 240, "faceColor": "#0b1026cc", "color": "#ffffff", "showSeconds": true},
    {"id": "title", "name": "Title", "type": "text", "x": 960, "y": 300, "size": 140,
     "weight": 800, "color": "#ffffff", "text": "LiveWall {hm}", "shadow": true,
     "animation": {"type": "float", "amount": 8, "speed": 0.4, "phase": 0}, "parallax": 0.3},
    {"id": "photo", "name": "Photo", "type": "image", "src": "assets/photo.png", "x": 960,
     "y": 540, "width": 640, "height": 360, "fit": "cover", "opacity": 0.9}
  ]
}
```

- Common layer fields: `id`, `name`, `type`, `x`, `y`, `opacity`, `rotation`, `visible`,
  `parallax` (-2..2), `animation` (`none`/`float`/`sway`/`pulse`/`spin`/`orbit` + `amount`, `speed`,
  `phase`).
- `image`: `src`, `width`, `height`, `fit` (`stretch`/`contain`/`cover`).
- `text`: `text`, `size`, `color`, `font`, `weight`, `align`, `shadow`. Tokens: `{hm}`, `{time}`,
  `{seconds}`, `{date}`, `{weekday}`, `{year}`, `{ampm}`, `{hours}`, `{minutes}`.
- `shape`: `shape` (`rect`/`circle`/`ring`/`triangle`/`line`), `width`, `height`, `color`, optional
  `gradient` (two colors) + `gradientAngle`, `radius`, `strokeWidth`.
- `particles`: `width`, `height` (field), `count`, `color`/`colors`, `size`, `speed`, `drift`,
  `direction`, `spread`, `gravity`, `twinkle`, `blur`, `seed`.
- `clock`: `width`, `height`, `color`, `faceColor`, `showSeconds`.

Run `livewall scene save --title ... --scene file.json --asset assets/photo.png=local.png` to
validate and install a scene created by hand or by another tool.

### `.livewall` packages

Export wraps the wallpaper directory (with normalized `project.json`) in a zip. Import validates every
entry and refuses unsafe archives; existing IDs are never overwritten (a unique suffix is added). This
is the local replacement for Steam Workshop sharing.

## Architecture

```
src/
  core/       Pure logic library (no GTK window code), unit tested:
    util, paths, json_util, models (validation), state (atomic persistence),
    thumbnail (ffmpeg + GdkPixbuf + cairo), scenefmt (scene validation),
    library (scan/import/export/remove via libarchive), render (HTML builders),
    playlists (rotation/shuffle), ipc (client protocol)
  engine/     GTK/WebKit engine + daemon:
    monitors (Gdk discovery + layout JSON), view (WallpaperView: WebKit + static overlay,
    pause/stop, JS eval, snapshot, desktop-icon UserScript/message bridge, file-URI drops),
    window (desktop/screensaver window + drag destination), desktop_icons (XDG Desktop scan,
    GIO icon cache/fallback, rename/trash/new-folder/import actions, GFileMonitor, xfdesktop
    detect/quit/restore), activity (Wnck active/fullscreen + XScreenSaver idle), engine
    (assignments, timers, playlists, screensaver, icon broadcast/actions, command dispatch,
    status), daemon (Gio Unix-socket JSON-lines server)
  ui/         GTK3 client: app shell/polling/drag-drop, library_view, playlists_view,
    editor_view, settings_share_view, widgets
  cli/        Single `livewall` binary: CLI commands, daemon entry (`run`/`_daemon`),
    auto-spawn, autostart, `ui` launcher
  generated/  assets.inc (embedded runtime.js + style.css + desktop-icons.js), produced at build time
data/
  runtime.js  Scene runtime (also embedded into the binary)
  style.css   UI stylesheet (also embedded)
  desktop-icons.js  Desktop icon layer runtime (injected as a UserScript, also embedded)
  wallpapers/ Built-in wallpapers and real preview thumbnails
  livewall.desktop
assets/       livewall.svg icon
scripts/      Build/test helper scripts (asset embedding, preview capture, dist)
tests/        C++ unit tests + Python Xvfb integration harnesses
```

- **Rendering** — every wallpaper becomes a `RenderSpec` (inline HTML or local URI) loaded in a
  `WebKitWebView` in an ephemeral `WebKitWebContext`. Wrappers for scene/video/image expose
  `__livewallSetPaused`, `__livewallSetMuted` and `__livewallDebug`; generic web wallpapers get a
  bootstrap user script providing `window.LIVEWALL_SETTINGS`, `window.livewall.on(...)` and fallback
  hooks. Built-in Nebula Shader is a GLSL fragment shader with a cursor-centred vortex warp (`uMouse`,
  `uSwirlStrength`, `uSwirlRadius`, `uSwirlSpin`, `uParallax`) and adjustable settings for vortex
  strength/radius/spin, mouse parallax, flow speed and accent colour. Solar System 3D renders its Sun,
  planets and moons with one instanced WebGL sphere draw call (ANGLE_instanced_arrays) using a single
  procedural surface shader; the asteroid belt and Kuiper belt are GPU-animated point clouds whose
  elliptical orbits (gravity, inclination, node, mean motion) are evaluated in the vertex shader.
  A 2D overlay canvas draws labels, hover rings and planet info; adaptive internal resolution keeps
  software WebGL (llvmpipe) responsive. A reduced 2D fallback is used only when WebGL or instancing is
  unavailable.
- **Desktop windows** — `Gdk.WindowTypeHint.DESKTOP`, keep-below, skip taskbar/pager, no focus, pinned
  to monitor geometry, with post-map geometry enforcement. Screensaver windows are normal keep-above
  windows covering each monitor. Normal desktop windows accept `text/uri-list` drops and forward them
  to the icon import path; screensaver and UI preview views never receive the icon overlay.
- **Desktop icons** — `engine/desktop_icons` resolves the XDG Desktop directory, builds the JSON
  payload, resolves icons through GIO content types + GtkIconTheme into a cache (with deterministic
  Cairo-rendered PNG fallbacks), watches the directory with `GFileMonitor`, and handles validated
  actions (rename rules reject empty, `/`, `.`, `..` and existing targets; new folders get unique
  names; trash uses `g_file_trash` with a freedesktop home-trash fallback for system-internal mounts).
  `data/desktop-icons.js` is injected at document start into desktop views only; it draws the grid and
  context menu inside WebKit, sends actions over a script-message bridge, and only takes pointer events
  on icons/menu so wallpaper mouse handlers keep working on empty desktop. The engine quits xfdesktop
  when the setting is enabled and restores it on disable/exit, and reports `desktop_icons`,
  `desktop_dir` and `desktop_item_count` in `livewall status`.
- **Pause/stop** — scenes and wrappers freeze natively (requestAnimationFrame stops, video pauses,
  last frame stays visible); generic web pages are hidden and replaced by the static preview. `stop`
  destroys the web view for both and resumes by reloading.
- **State** — `~/.config/livewall/settings.json` and `state.json` are written atomically; corrupt
  files are backed up with a timestamp and replaced by defaults. User data is under
  `~/.local/share/livewall/wallpapers`, cache under `~/.cache/livewall`.
- **Testing hooks for overrides** — `LIVEWALL_CONFIG_DIR`, `LIVEWALL_DATA_DIR`, `LIVEWALL_CACHE_DIR`,
  `LIVEWALL_SOCKET`, `LIVEWALL_BUILTIN_DIR`, `LIVEWALL_DATA_ROOT`, `LIVEWALL_LOG`,
  `LIVEWALL_NO_AUTOSPAWN`; UI test hooks `LIVEWALL_UI_TAB`, `LIVEWALL_UI_SHOT`,
  `LIVEWALL_UI_AUTOCLOSE_MS`, `LIVEWALL_UI_IMPORT_PATH`, `LIVEWALL_UI_EXPORT_SPEC`,
  `LIVEWALL_WEBKIT_SOFTWARE`.

## Testing

```bash
make unit                              # C++ unit tests only (fast, no X server)
make test                              # unit + engine/CLI + UI/editor + desktop-icon Xvfb suites
python3 tests/test_engine.py           # engine/CLI integration only (uses Xvfb :71, xdotool, xfwm4)
python3 tests/test_ui.py               # UI/editor integration only (uses Xvfb :72, xdotool)
dbus-run-session -- python3 tests/test_icons.py  # desktop icons (uses Xvfb :75, xdotool, xfwm4, xfdesktop)
```

The integration tests start their own Xvfb displays and engine sandboxes with temporary config/data/
desktop directories — they never touch the user's live desktop or configuration. They render every
built-in and check frame diffs, drive real fullscreen windows for auto-pause, simulate mouse/keyboard
input for the screensaver, verify Nebula Shader's cursor vortex uniforms/pointer tracking/settings,
Solar System 3D's WebGL/instanced rendering, N-body bodies/moons, Kuiper belt count/density, all 11 settings and clamping, camera drag/zoom, Simple Clock rendering, panel-inset icon padding
via `_NET_WORKAREA`, click actual UI controls with `xdotool`, exercise the scrollable detail panel,
desktop icon selection, context menus, native dialogs
and keyboard shortcuts, drag real file URIs from a GTK drag source onto the desktop, verify live
`GFileMonitor` updates, and run a real xfdesktop to test replace/restore/disable behaviour (the icon
suite runs in a private D-Bus session so xfdesktop never touches the live session). Screenshots and
artifacts are saved under `tests/artifacts/`. `make dist` produces the release source archive.

## Security notes & limitations

- **Local HTML wallpapers are trusted code.** LiveWall blocks popups, permission requests and
  post-load navigation, uses an ephemeral WebKit context, and disables universal file access, but a
  web wallpaper is ordinary HTML/JS running with your user's privileges (like any browser page opened
  locally). Only import web wallpapers you trust.
- **Desktop icons** are a LiveWall-implemented layer for XFCE-style desktops: it replaces `xfdesktop`
  (quit + restore on exit/disable) while enabled. Icon placement is a fixed left-to-right column grid
  (not free positioning), rubber-band multi-select and desktop-menu plugins from xfdesktop are not
  implemented, and other desktop shells that do not use `xfdesktop` may need `desktop_icons` disabled
  to avoid overlapping their own icon layer.
- **Steam Workshop / Android / Windows features** are intentionally out of scope: sharing is via
  `.livewall` packages, there is no mobile app or Razer Chroma/iCUE integration, and there is no full
  3D model/scene editor. WebGL wallpapers cover real-time shader graphics.
- **Application wallpapers are not supported** (upstream removed them for security; LiveWall never
  implemented them).
- **X11 only** — tested on XFCE/X11; DPMS/compositor-specific tricks are not used, and behaviour can
  vary with other window managers that treat `_NET_WM_WINDOW_TYPE_DESKTOP` differently.
- Animations run inside WebKit; on machines without GPU acceleration WebGL fallbacks or lower FPS
  limits are recommended (Settings → Hardware acceleration / Max animation frame rate). When Hardware
  acceleration is off, LiveWall keeps EGL on Mesa software rendering so GPU-vendor compiler libraries
  (e.g. NVIDIA EGL/gpucomp, ~100 MB) are not loaded into every process; WebKit processes also run with
  a document-viewer cache model and bounded memory-pressure settings. For the lightest setup choose
  Simple Clock and disable unused tabs/previews.

## License

MIT — see [LICENSE](LICENSE). All bundled wallpapers, the scene runtime, UI design and documentation
are original works created for this project.
