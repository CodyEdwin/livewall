#include "engine.h"

#include "core/paths.h"
#include "core/playlists.h"
#include "core/render.h"
#include "core/scenefmt.h"

#include <gdk/gdk.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>

#ifndef LIVEWALL_VERSION
#define LIVEWALL_VERSION "0.0.0"
#endif

namespace lw::engine {

namespace {

double now_sec() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

std::string req_str(JsonObject* o, const char* key) {
    if (!o || !jhas(o, key) || !JSON_NODE_HOLDS_VALUE(json_object_get_member(o, key)) ||
        json_node_get_value_type(json_object_get_member(o, key)) != G_TYPE_STRING) {
        throw Error(std::string("missing string field '") + key + "'");
    }
    return jstr(o, key);
}

std::string opt_str(JsonObject* o, const char* key, const std::string& def = "") {
    if (!o || !jhas(o, key) || JSON_NODE_HOLDS_NULL(json_object_get_member(o, key))) return def;
    JsonNode* n = json_object_get_member(o, key);
    if (!JSON_NODE_HOLDS_VALUE(n) || json_node_get_value_type(n) != G_TYPE_STRING) return def;
    return jstr(o, key);
}

JsonNode* wallpaper_reply_node(const Wallpaper& w) {
    JsonNode* n = project_to_json(w.project).release();
    j_set_bool(json_node_get_object(n), "builtin", w.builtin);
    return n;
}

} // namespace

Engine::Engine(const fs::path& layout_file, const fs::path& config_dir, const fs::path& builtin_dir,
               const fs::path& user_dir)
    : layout_file_(layout_file),
      fixed_layout_(!layout_file.empty()),
      store_(config_dir),
      library_(builtin_dir, user_dir),
      rng_((static_cast<uint64_t>(std::random_device{}()) << 32) ^ std::random_device{}()) {
    if (fixed_layout_) monitors_ = load_layout_file(layout_file_);
}

Engine::~Engine() {
    if (started_) shutdown();
}

void Engine::shutdown() {
    if (tick_source_) { g_source_remove(tick_source_); tick_source_ = 0; }
    if (activity_source_) { g_source_remove(activity_source_); activity_source_ = 0; }
    if (debug_source_) { g_source_remove(debug_source_); debug_source_ = 0; }
    if (monitors_source_) { g_source_remove(monitors_source_); monitors_source_ = 0; }
    GdkDisplay* display = gdk_display_get_default();
    if (display && monitor_added_handler_) g_signal_handler_disconnect(display, monitor_added_handler_);
    if (display && monitor_removed_handler_) g_signal_handler_disconnect(display, monitor_removed_handler_);
    monitor_added_handler_ = monitor_removed_handler_ = 0;
    saver_windows_.clear();
    windows_.clear();
    screensaver_active_ = false;
    icons_.set_change_callback({});
    icons_.stop_monitor();
    if (replaced_xfdesktop_) {
        std::string err;
        if (!xfdesktop_start(&err)) runtime_errors_.push_back("xfdesktop restore: " + err);
        replaced_xfdesktop_ = false;
    }
    started_ = false;
}

void Engine::start() {
    if (started_) return;
    started_ = true;
    refresh_monitors();
    apply_desktop_icons_setting();
    tick_source_ = g_timeout_add(200, on_tick_cb, this);
    activity_source_ = g_timeout_add(500, on_activity_cb, this);
    debug_source_ = g_timeout_add(400, on_debug_cb, this);
    GdkDisplay* display = gdk_display_get_default();
    if (display && !fixed_layout_) {
        monitor_added_handler_ = g_signal_connect(display, "monitor-added", G_CALLBACK(on_gdk_monitor_signal), this);
        monitor_removed_handler_ = g_signal_connect(display, "monitor-removed", G_CALLBACK(on_gdk_monitor_signal), this);
    }
    refresh_activity();
}

void Engine::apply_desktop_icons_setting() {
    if (!started_) return;
    if (store_.settings.desktop_icons) {
        icons_.set_change_callback([this] { on_desktop_icons_changed(); });
        icons_.refresh();
        icons_.start_monitor();
        if (!replaced_xfdesktop_ && xfdesktop_is_running()) {
            std::string err;
            if (xfdesktop_quit(&err)) replaced_xfdesktop_ = true;
            else runtime_errors_.push_back("xfdesktop quit: " + err);
        }
    } else {
        icons_.set_change_callback({});
        icons_.stop_monitor();
        if (replaced_xfdesktop_) {
            std::string err;
            if (!xfdesktop_start(&err)) runtime_errors_.push_back("xfdesktop start: " + err);
            replaced_xfdesktop_ = false;
        }
    }
    push_desktop_icons();
}

void Engine::push_desktop_icons() {
    bool enabled = store_.settings.desktop_icons;
    for (auto& [mid, win] : windows_) {
        const Monitor& m = win->monitor();
        ScreenInsets inset = workarea_insets_for_monitor(m.x, m.y, m.width, m.height);
        win->view().set_desktop_icons(enabled, icons_.payload_json_with_insets(inset));
    }
    workarea_sig_ = workarea_signature();
}

void Engine::on_desktop_icons_changed() {
    push_desktop_icons();
    broadcast_state();
}

void Engine::handle_desktop_message(const std::string& message, GtkWindow* parent) {
    if (!store_.settings.desktop_icons) return;
    icons_.handle_message(message, parent);
}

void Engine::on_files_dropped(const std::vector<std::string>& paths) {
    if (!store_.settings.desktop_icons) return;
    std::vector<fs::path> sources;
    sources.reserve(paths.size());
    for (const auto& p : paths) sources.emplace_back(p);
    std::vector<std::string> errors;
    icons_.import_paths(sources, &errors);
    for (const auto& e : errors) runtime_errors_.push_back("drop: " + e);
    if (!errors.empty()) broadcast_state();
}

gboolean Engine::on_tick_cb(gpointer data) {
    auto* self = static_cast<Engine*>(data);
    if (!self || !self->started_) return G_SOURCE_REMOVE;
    double now = now_sec();
    bool changed = self->rotate_due_playlists(now);
    changed = self->rotate_screensaver(now) || changed;
    if (changed) self->broadcast_state();
    return G_SOURCE_CONTINUE;
}

gboolean Engine::on_activity_cb(gpointer data) {
    auto* self = static_cast<Engine*>(data);
    if (!self || !self->started_) return G_SOURCE_REMOVE;
    self->refresh_activity();
    return G_SOURCE_CONTINUE;
}

gboolean Engine::on_debug_cb(gpointer data) {
    auto* self = static_cast<Engine*>(data);
    if (!self || !self->started_) return G_SOURCE_REMOVE;
    self->debug_tick();
    return G_SOURCE_CONTINUE;
}

void Engine::on_gdk_monitor_signal(GdkDisplay* display, GdkMonitor* monitor, gpointer data) {
    (void)display;
    (void)monitor;
    auto* self = static_cast<Engine*>(data);
    if (!self || self->fixed_layout_) return;
    if (self->monitors_source_ == 0) self->monitors_source_ = g_timeout_add(350, on_monitors_changed_cb, self);
}

gboolean Engine::on_monitors_changed_cb(gpointer data) {
    auto* self = static_cast<Engine*>(data);
    self->monitors_source_ = 0;
    if (!self || !self->started_) return G_SOURCE_REMOVE;
    try {
        self->refresh_monitors();
    } catch (const std::exception& exc) {
        self->runtime_errors_.push_back(std::string("monitor refresh: ") + exc.what());
    }
    self->broadcast_state();
    return G_SOURCE_REMOVE;
}

void Engine::debug_tick() {
    double now = now_sec();
    for (auto& [mid, win] : windows_) {
        win->view().query_debug();
        // Watchdog: a video can occasionally stay in HAVE_NOTHING if the media
        // pipeline fails to start (for example when another process is opening
        // the same media file). Reload the renderer a couple of times.
        if (win->view().mode() != "playing" || !win->view().loaded()) continue;
        Assignment a = store_.get_assignment(mid);
        if (!a.wallpaper) continue;
        const Wallpaper* w = library_.get(*a.wallpaper);
        if (!w || w->project.type != "video") continue;
        const std::string& dbg = win->view().last_debug_json();
        if (dbg.empty()) continue;
        int ready = -1, frames = 0;
        try {
            JDoc d = JDoc::parse(dbg, "debug");
            ready = static_cast<int>(jint(d.obj(), "readyState", -1));
            frames = static_cast<int>(jint(d.obj(), "frames", 0));
        } catch (const std::exception&) {
            continue;
        }
        if (ready >= 2) continue;
        if (frames > 0 && ready < 0) continue;
        auto st = load_started_.find(mid);
        double started = st == load_started_.end() ? now : st->second;
        if (load_started_.find(mid) == load_started_.end()) {
            load_started_[mid] = now;
            continue;
        }
        if (now - started < 2.5) continue;
        int& tries = load_retries_[mid];
        if (tries >= 3) continue;
        ++tries;
        runtime_errors_.push_back("video stalled on " + mid + " (" + *a.wallpaper + "), retry " + std::to_string(tries));
        display_monitor(mid, true);
        apply_pause_states();
    }
    for (auto& [mid, win] : saver_windows_) win->view().query_debug();
    // Panels/docks may map after the engine at login (or the user may resize/move
    // them): refresh icon padding when the EWMH work area changes.
    if (started_ && store_.settings.desktop_icons) {
        std::string sig = workarea_signature();
        if (sig != workarea_sig_) {
            workarea_sig_ = sig;
            push_desktop_icons();
        }
    }
    // If xfdesktop appears after startup (session autostart race or manual start),
    // replace it while desktop icons are enabled so the two layers never stack.
    if (started_ && store_.settings.desktop_icons && !replaced_xfdesktop_ && now - last_xfdesktop_try_ > 5.0 &&
        xfdesktop_is_running()) {
        last_xfdesktop_try_ = now;
        std::string err;
        if (xfdesktop_quit(&err)) {
            replaced_xfdesktop_ = true;
            broadcast_state();
        } else {
            runtime_errors_.push_back("xfdesktop quit: " + err);
        }
    }
}

void Engine::broadcast_state() const {
    if (!state_listener_) return;
    try {
        state_listener_(status_json().dump(false));
    } catch (const std::exception&) {
    }
}

const Monitor* Engine::find_monitor(const std::string& id) const {
    for (const auto& m : monitors_)
        if (m.id == id) return &m;
    return nullptr;
}

const Monitor* Engine::primary_monitor() const {
    for (const auto& m : monitors_)
        if (m.primary) return &m;
    return monitors_.empty() ? nullptr : &monitors_.front();
}

std::string Engine::primary_monitor_id() const {
    const Monitor* m = primary_monitor();
    return m ? m->id : "";
}

std::string Engine::fallback_wallpaper(const std::set<std::string>& exclude) const {
    for (const char* pref : {"aurora-drift", "matrix-rain", "nebula-shader"}) {
        if (!exclude.count(pref) && library_.get(pref)) return pref;
    }
    for (const auto& id : library_.sorted_ids()) {
        if (!exclude.count(id)) return id;
    }
    return "";
}

Assignment Engine::ensure_assignment(const Monitor& m) {
    Assignment a = store_.get_assignment(m.id);
    bool changed = false;
    if (!a.wallpaper || !library_.get(*a.wallpaper)) {
        std::string fb = fallback_wallpaper();
        if (fb.empty()) {
            a.wallpaper.reset();
        } else {
            a.wallpaper = fb;
        }
        changed = true;
    }
    if (a.playlist && !store_.get_playlist(*a.playlist)) {
        a.playlist.reset();
        changed = true;
    }
    if (changed && a.wallpaper) store_.set_assignment(m.id, a.wallpaper, a.playlist);
    return a;
}

void Engine::display_monitor(const std::string& monitor_id, bool retry) {
    auto it = windows_.find(monitor_id);
    const Monitor* m = find_monitor(monitor_id);
    if (it == windows_.end() || !m) return;
    if (!retry) load_retries_[monitor_id] = 0;
    load_started_[monitor_id] = now_sec();
    Assignment a = ensure_assignment(*m);
    if (!a.wallpaper) return;
    const Wallpaper* wall = library_.get(*a.wallpaper);
    if (!wall) return;
    it->second->view().load_wallpaper(*wall, store_.stored_wallpaper_settings(wall->id), store_.settings.fps_limit,
                                      store_.settings.mute_video);
}

void Engine::apply_pause_states() {
    pause_reason_ = screensaver_active_ ? "screensaver"
                    : user_paused_     ? "manual"
                    : activity_paused_ ? (store_.settings.pause_mode == "any" ? "any" : "fullscreen")
                                       : "";
    for (auto& [mid, win] : windows_) {
        if (screensaver_active_) {
            if (win->visible()) gtk_widget_hide(win->widget());
            // Free normal wallpaper renderers while the screensaver covers the
            // desktop; resume() reloads them when the screensaver exits.
            win->view().pause("stop");
        } else {
            if (!win->visible()) win->show();
            if (user_paused_) win->view().pause("pause");
            else if (activity_paused_) win->view().pause(store_.settings.pause_action);
            else win->view().resume();
        }
    }
    for (auto& [mid, win] : saver_windows_) {
        if (screensaver_active_) win->view().resume();
    }
}

void Engine::refresh_monitors() {
    if (screensaver_active_) leave_screensaver(false);
    std::vector<Monitor> new_mons = fixed_layout_ ? load_layout_file(layout_file_) : discover_monitors();
    monitors_ = new_mons;
    std::set<std::string> ids;
    for (const auto& m : monitors_) ids.insert(m.id);
    for (auto it = windows_.begin(); it != windows_.end();) {
        if (!ids.count(it->first)) {
            load_started_.erase(it->first);
            load_retries_.erase(it->first);
            it = windows_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = next_due_.begin(); it != next_due_.end();) {
        if (!ids.count(it->first)) it = next_due_.erase(it);
        else ++it;
    }
    double now = now_sec();
    for (const auto& m : monitors_) {
        auto it = windows_.find(m.id);
        if (it == windows_.end()) {
            auto win = std::make_unique<WallpaperWindow>(m, false, store_.settings.hardware_acceleration,
                                                         store_.settings.fps_limit, store_.settings.mute_video);
            auto* wptr = win.get();
            win->view().set_desktop_message_callback([this, wptr](const std::string& msg) {
                handle_desktop_message(msg, wptr ? wptr->gtk_window() : nullptr);
            });
            win->set_drop_callback([this](const std::vector<std::string>& paths) { on_files_dropped(paths); });
            windows_[m.id] = std::move(win);
            Assignment a = ensure_assignment(m);
            if (a.playlist) {
                const Playlist* pl = store_.get_playlist(*a.playlist);
                if (!next_due_.count(m.id)) next_due_[m.id] = now + (pl ? pl->interval : 30.0);
            }
            display_monitor(m.id);
        } else {
            it->second->set_monitor(m);
            ensure_assignment(m);
            display_monitor(m.id);
        }
    }
    push_desktop_icons();
    apply_pause_states();
}

void Engine::recreate_windows() {
    if (screensaver_active_) leave_screensaver(false);
    windows_.clear();
    next_due_.clear();
    refresh_monitors();
}

void Engine::reload_windows_for_wallpaper(const std::string& wallpaper_id) {
    for (const auto& m : monitors_) {
        Assignment a = store_.get_assignment(m.id);
        if (a.wallpaper && *a.wallpaper == wallpaper_id) display_monitor(m.id);
    }
    if (screensaver_active_ && saver_current_ == wallpaper_id) load_saver_wallpaper();
}

void Engine::sync_playlist_due(const std::string& playlist_id) {
    const Playlist* pl = store_.get_playlist(playlist_id);
    double now = now_sec();
    for (const auto& [mid, a] : store_.state.assignments) {
        if (a.playlist && *a.playlist == playlist_id) {
            if (pl) next_due_[mid] = now + pl->interval;
            else next_due_.erase(mid);
        }
    }
}

void Engine::refresh_activity() {
    ActiveWindow aw = activity_.active_window(static_cast<pid_t>(getpid()), monitors_);
    long long idle = activity_.idle_ms();
    active_window_ = aw;
    idle_ms_ = idle;
    bool fullscreen = aw.valid && !aw.is_own && !aw.is_desktop && aw.fullscreen;
    bool any = aw.valid && !aw.is_own && !aw.is_desktop;
    const Settings& s = store_.settings;
    bool new_auto = s.pause_mode == "fullscreen" ? fullscreen : s.pause_mode == "any" ? any : false;
    bool changed = false;
    if (screensaver_active_) {
        bool exit = false;
        if (!s.screensaver_enabled && !screensaver_manual_) exit = true;
        if (screensaver_manual_) {
            if (idle >= 0) {
                if (!saver_armed_ && idle >= 600) saver_armed_ = true;
                // Activity polling runs every 500 ms, so after real input the first
                // sample can already be up to ~500 ms; anything below 900 ms is "recent".
                if (saver_armed_ && idle < 900) exit = true;
            }
        } else if (idle >= 0 && idle < 900) {
            // An automatically entered screensaver only exists while idle >= timeout (>= 5 s),
            // so a low idle value here always means the user just provided input.
            exit = true;
        }
        if (exit) {
            leave_screensaver(false);
            changed = true;
        }
    } else if (s.screensaver_enabled && idle >= 0 && idle >= static_cast<long long>(s.screensaver_timeout) * 1000LL &&
               !fullscreen) {
        if (enter_screensaver(false)) changed = true;
    }
    if (new_auto != activity_paused_) {
        activity_paused_ = new_auto;
        changed = true;
    }
    if (changed) {
        apply_pause_states();
        broadcast_state();
    }
}

std::vector<std::string> Engine::screensaver_items() const {
    std::vector<std::string> items;
    const Playlist* pl = store_.get_playlist(store_.settings.screensaver_playlist);
    if (pl) items = playlist::existing_items(*pl, library_.ids());
    if (items.empty()) {
        for (const auto& id : library_.sorted_ids()) items.push_back(id);
    }
    return items;
}

double Engine::screensaver_interval() const {
    const Playlist* pl = store_.get_playlist(store_.settings.screensaver_playlist);
    return pl ? pl->interval : 30.0;
}

bool Engine::enter_screensaver(bool manual) {
    if (screensaver_active_) return false;
    if (monitors_.empty()) return false;
    std::vector<std::string> items = screensaver_items();
    if (items.empty()) return false;
    const Playlist* pl = store_.get_playlist(store_.settings.screensaver_playlist);
    Playlist active{"screensaver-active", "Screensaver", items, screensaver_interval(), pl ? pl->shuffle : false};
    std::string current = active.shuffle ? playlist::pick_next(active, "", library_.ids(), 1, &rng_) : items.front();
    if (current.empty()) current = items.front();
    saver_current_ = current;
    saver_due_ = now_sec() + active.interval;
    screensaver_active_ = true;
    screensaver_manual_ = manual;
    saver_armed_ = false;
    for (const auto& m : monitors_) {
        auto win = std::make_unique<WallpaperWindow>(m, true, store_.settings.hardware_acceleration,
                                                     store_.settings.fps_limit, store_.settings.mute_video);
        const Wallpaper* wall = library_.get(saver_current_);
        if (wall) {
            win->view().load_wallpaper(*wall, store_.stored_wallpaper_settings(wall->id), store_.settings.fps_limit,
                                       store_.settings.mute_video);
        }
        saver_windows_[m.id] = std::move(win);
    }
    apply_pause_states();
    return true;
}

void Engine::leave_screensaver(bool notify) {
    if (!screensaver_active_) return;
    screensaver_active_ = false;
    screensaver_manual_ = false;
    saver_armed_ = false;
    saver_windows_.clear();
    saver_current_.clear();
    apply_pause_states();
    if (notify) broadcast_state();
}

void Engine::load_saver_wallpaper() {
    const Wallpaper* wall = library_.get(saver_current_);
    if (!wall) return;
    for (auto& [mid, win] : saver_windows_) {
        if (!win->visible()) win->show();
        win->view().load_wallpaper(*wall, store_.stored_wallpaper_settings(wall->id), store_.settings.fps_limit,
                                   store_.settings.mute_video);
    }
}

bool Engine::rotate_screensaver(double now) {
    if (!screensaver_active_ || now < saver_due_) return false;
    for (const auto& [mid, win] : saver_windows_) {
        if (!win->view().loaded() || win->view().loading()) {
            saver_due_ = now + 0.3;
            return false;
        }
    }
    auto items = screensaver_items();
    if (items.empty()) return false;
    const Playlist* pl = store_.get_playlist(store_.settings.screensaver_playlist);
    Playlist active{"screensaver-active", "Screensaver", items, screensaver_interval(), pl ? pl->shuffle : false};
    saver_due_ = now + active.interval;
    std::string next = playlist::pick_next(active, saver_current_, library_.ids(), 1, &rng_);
    if (next.empty() || next == saver_current_) return false;
    saver_current_ = next;
    load_saver_wallpaper();
    return true;
}

void Engine::advance_monitor(const std::string& monitor_id, int direction) {
    const Monitor* m = find_monitor(monitor_id);
    if (!m) throw Error("unknown monitor: " + monitor_id);
    Assignment a = ensure_assignment(*m);
    std::set<std::string> avail = library_.ids();
    std::string current = a.wallpaper.value_or("");
    if (a.playlist) {
        const Playlist* pl = store_.get_playlist(*a.playlist);
        if (pl) {
            std::string next = playlist::pick_next(*pl, current, avail, direction, &rng_);
            if (next.empty()) throw Error("playlist has no playable wallpapers");
            store_.set_assignment(monitor_id, next, pl->id);
            next_due_[monitor_id] = now_sec() + pl->interval;
            display_monitor(monitor_id);
            apply_pause_states();
            return;
        }
    }
    auto ids = library_.sorted_ids();
    if (ids.empty()) throw Error("library is empty");
    auto it = std::find(ids.begin(), ids.end(), current);
    long idx = it == ids.end() ? (direction >= 0 ? -1 : 0) : static_cast<long>(it - ids.begin());
    long n = static_cast<long>(ids.size());
    long next_idx = ((idx + (direction >= 0 ? 1 : -1)) % n + n) % n;
    store_.set_assignment(monitor_id, ids[static_cast<std::size_t>(next_idx)], std::nullopt);
    next_due_.erase(monitor_id);
    display_monitor(monitor_id);
    apply_pause_states();
}

bool Engine::rotate_due_playlists(double now) {
    bool changed = false;
    std::vector<std::string> due;
    for (const auto& [mid, t] : next_due_) {
        if (now >= t) due.push_back(mid);
    }
    for (const auto& mid : due) {
        const Monitor* m = find_monitor(mid);
        if (!m) {
            next_due_.erase(mid);
            continue;
        }
        Assignment a = store_.get_assignment(mid);
        if (!a.playlist) {
            next_due_.erase(mid);
            continue;
        }
        const Playlist* pl = store_.get_playlist(*a.playlist);
        if (!pl) {
            next_due_.erase(mid);
            continue;
        }
        auto wit = windows_.find(mid);
        if (wit != windows_.end() && (wit->second->view().loading() || !wit->second->view().loaded())) {
            // Never start another rotation while the current wallpaper is still loading.
            next_due_[mid] = now + 0.4;
            continue;
        }
        std::string next = playlist::pick_next(*pl, a.wallpaper.value_or(""), library_.ids(), 1, &rng_);
        next_due_[mid] = now + pl->interval;
        if (next.empty() || next == a.wallpaper.value_or("")) continue;
        store_.set_assignment(mid, next, pl->id);
        display_monitor(mid);
        changed = true;
    }
    if (changed) apply_pause_states();
    return changed;
}

std::vector<std::string> Engine::resolve_target_monitors(JsonObject* req) const {
    std::string monitor = opt_str(req, "monitor", "");
    if (monitor == "all") {
        std::vector<std::string> out;
        for (const auto& m : monitors_) out.push_back(m.id);
        if (out.empty()) throw Error("no monitors available");
        return out;
    }
    if (monitor.empty()) {
        std::string pid = primary_monitor_id();
        if (pid.empty()) throw Error("no monitors available");
        return {pid};
    }
    if (!find_monitor(monitor)) throw Error("unknown monitor: " + monitor);
    return {monitor};
}

void Engine::op_apply(JsonObject* req, JsonObject* reply) {
    std::string wid = req_str(req, "wallpaper");
    library_.require(wid);
    auto targets = resolve_target_monitors(req);
    JsonNode* applied = jn_array();
    for (const auto& mid : targets) {
        store_.set_assignment(mid, wid, std::nullopt);
        next_due_.erase(mid);
        display_monitor(mid);
        j_arr_add_string(json_node_get_array(applied), mid);
    }
    apply_pause_states();
    j_set_node(reply, "applied", applied);
}

void Engine::op_advance(JsonObject* req, JsonObject* reply, int direction) {
    std::string monitor = opt_str(req, "monitor", "");
    if (monitor.empty()) monitor = primary_monitor_id();
    if (monitor == "all") {
        for (const auto& m : monitors_) advance_monitor(m.id, direction);
        j_set_string(reply, "monitor", "all");
    } else {
        advance_monitor(monitor, direction);
        j_set_string(reply, "monitor", monitor);
    }
    Assignment a = store_.get_assignment(monitor == "all" ? primary_monitor_id() : monitor);
    if (a.wallpaper) j_set_string(reply, "wallpaper", *a.wallpaper);
}

void Engine::op_play_playlist(JsonObject* req, JsonObject* reply) {
    std::string pid = req_str(req, "id");
    const Playlist* pl = store_.get_playlist(pid);
    if (!pl) throw Error("unknown playlist: " + pid);
    auto items = playlist::existing_items(*pl, library_.ids());
    if (items.empty()) throw Error("playlist is empty or references missing wallpapers");
    auto targets = resolve_target_monitors(req);
    std::string first = pl->shuffle ? playlist::pick_next(*pl, "", library_.ids(), 1, &rng_) : items.front();
    if (first.empty()) first = items.front();
    double now = now_sec();
    for (const auto& mid : targets) {
        store_.set_assignment(mid, first, pid);
        next_due_[mid] = now + pl->interval;
        display_monitor(mid);
    }
    apply_pause_states();
    j_set_node(reply, "playlist", playlist_to_json(*pl).release());
    j_set_node(reply, "applied", jn_str_array(targets));
    j_set_string(reply, "wallpaper", first);
}

void Engine::op_upsert_playlist(JsonObject* req, JsonObject* reply) {
    JsonObject* pobj = jobj(req, "playlist");
    if (!pobj) throw Error("missing playlist object");
    Playlist p = store_.upsert_playlist(pobj);
    sync_playlist_due(p.id);
    j_set_node(reply, "playlist", playlist_to_json(p).release());
}

void Engine::op_delete_playlist(JsonObject* req, JsonObject* reply) {
    std::string pid = req_str(req, "id");
    next_due_.erase(pid); // harmless if not a key
    bool deleted = store_.delete_playlist(pid);
    j_set_bool(reply, "deleted", deleted);
}

void Engine::op_update_settings(JsonObject* req, JsonObject* reply) {
    JsonObject* changes = jobj(req, "settings");
    if (!changes) throw Error("missing settings object");
    Settings old = store_.settings;
    Settings neu = store_.update_settings(changes);
    bool recreate = old.hardware_acceleration != neu.hardware_acceleration || old.fps_limit != neu.fps_limit;
    bool icons_changed = old.desktop_icons != neu.desktop_icons;
    if (old.mute_video != neu.mute_video) {
        for (auto& [mid, win] : windows_) win->view().set_muted(neu.mute_video);
        for (auto& [mid, win] : saver_windows_) win->view().set_muted(neu.mute_video);
    }
    if (recreate) {
        recreate_windows();
    } else {
        refresh_activity();
    }
    if (icons_changed) apply_desktop_icons_setting();
    j_set_node(reply, "settings", settings_to_json(store_.settings).release());
}

void Engine::op_set_wallpaper_setting(JsonObject* req, JsonObject* reply) {
    std::string wid = req_str(req, "wallpaper");
    std::string key = req_str(req, "key");
    const Wallpaper& wall = library_.require(wid);
    const SettingDef* def = nullptr;
    for (const auto& d : wall.project.settings)
        if (d.key == key) def = &d;
    if (!def) throw Error("unknown setting '" + key + "' for wallpaper " + wid);
    auto raw_val = setting_value_from_node(req ? json_object_get_member(req, "value") : nullptr);
    SettingValue norm = normalize_setting_value(*def, raw_val ? &*raw_val : nullptr);
    store_.set_wallpaper_setting(wid, key, norm);
    reload_windows_for_wallpaper(wid);
    apply_pause_states();
    j_set_string(reply, "wallpaper", wid);
    j_set_string(reply, "key", key);
    j_set_node(reply, "value", setting_value_to_node(norm));
}

void Engine::op_delete_wallpaper(JsonObject* req, JsonObject* reply) {
    std::string wid = req_str(req, "id");
    library_.remove(wid); // throws for builtin or missing
    bool cleanup = false;
    for (auto& pl : store_.playlists()) {
        auto& items = pl.items;
        auto before = items.size();
        items.erase(std::remove(items.begin(), items.end(), wid), items.end());
        if (items.size() != before) cleanup = true;
    }
    for (auto& [mid, a] : store_.state.assignments) {
        if (a.wallpaper && *a.wallpaper == wid) {
            a.wallpaper = fallback_wallpaper({wid});
            cleanup = true;
        }
    }
    if (store_.state.wallpaper_settings.erase(wid)) cleanup = true;
    if (cleanup) store_.save_state();
    if (screensaver_active_) leave_screensaver(false);
    for (const auto& m : monitors_) display_monitor(m.id);
    apply_pause_states();
    j_set_bool(reply, "deleted", true);
}

void Engine::op_import(JsonObject* req, JsonObject* reply, bool folder) {
    std::string path = req_str(req, "path");
    std::string title = opt_str(req, "title");
    std::string author = opt_str(req, "author", "You");
    std::string desc = opt_str(req, "description");
    Wallpaper w = folder ? library_.import_folder(path, title, author, desc) : library_.import_file(path, title, author, desc);
    j_set_node(reply, "wallpaper", wallpaper_reply_node(w));
}

void Engine::op_export(JsonObject* req, JsonObject* reply) {
    std::string id = req_str(req, "id");
    std::string dest = req_str(req, "dest");
    fs::path out = library_.export_package(id, dest);
    j_set_string(reply, "path", out.string());
}

void Engine::op_save_scene(JsonObject* req, JsonObject* reply) {
    std::string title = req_str(req, "title");
    std::string scene_json = req_str(req, "scene_json");
    std::string author = opt_str(req, "author", "You");
    std::string desc = opt_str(req, "description");
    std::string thumb_b64 = opt_str(req, "thumbnail_b64");
    std::string thumb = thumb_b64.empty() ? "" : base64_decode(thumb_b64);
    std::map<std::string, fs::path> assets;
    if (JsonObject* ao = jobj(req, "assets")) {
        GList* members = json_object_get_members(ao);
        for (GList* l = members; l; l = l->next) {
            const char* rel = static_cast<const char*>(l->data);
            JsonNode* v = json_object_get_member(ao, rel);
            if (v && JSON_NODE_HOLDS_VALUE(v) && json_node_get_value_type(v) == G_TYPE_STRING) {
                assets[rel] = fs::path(json_node_get_string(v));
            }
        }
        g_list_free(members);
    }
    std::vector<SettingDef> settings;
    if (JsonNode* sn = json_object_get_member(req, "settings")) {
        if (JSON_NODE_HOLDS_ARRAY(sn)) settings = validate_settings_defs(json_node_get_array(sn));
    }
    Wallpaper w = library_.save_scene(scene_json, title, author, desc, thumb, assets, settings);
    j_set_node(reply, "wallpaper", wallpaper_reply_node(w));
}

void Engine::op_playlists(JsonObject* req, JsonObject* reply) {
    (void)req;
    j_set_node(reply, "playlists", playlists_to_json(store_.playlists()).release());
}

void Engine::op_screensaver(JsonObject* req, JsonObject* reply) {
    std::string action = opt_str(req, "action", "on");
    if (action == "off") {
        leave_screensaver(false);
    } else if (action == "toggle") {
        if (screensaver_active_) leave_screensaver(false);
        else enter_screensaver(true);
    } else if (action == "on") {
        enter_screensaver(true);
    } else {
        throw Error("unknown screensaver action: " + action);
    }
    j_set_bool(reply, "active", screensaver_active_);
    if (screensaver_active_) j_set_string(reply, "wallpaper", saver_current_);
}

void Engine::op_refresh_library(JsonObject* req, JsonObject* reply) {
    (void)req;
    (void)reply;
    library_.refresh();
    if (screensaver_active_) leave_screensaver(false);
    for (const auto& m : monitors_) {
        ensure_assignment(m);
        display_monitor(m.id);
    }
    apply_pause_states();
}

void Engine::op_get_scene(JsonObject* req, JsonObject* reply) {
    std::string id = req_str(req, "id");
    const Wallpaper& wall = library_.require(id);
    if (wall.project.type != "scene") throw Error("wallpaper is not a scene: " + id);
    std::string text;
    if (!read_file(wall.entry_path(), text, 8 * 1024 * 1024)) throw Error("cannot read scene file");
    JDoc scene = JDoc::parse(text, "scene");
    j_set_node(reply, "scene", scene.release());
    j_set_string(reply, "root", wall.root.string());
}

JDoc Engine::handle_command(JsonObject* req) {
    if (!req) throw Error("invalid request");
    std::string cmd = req_str(req, "cmd");
    if (cmd == "ping") {
        JDoc r = JDoc::object();
        j_set_bool(r.obj(), "ok", true);
        j_set_bool(r.obj(), "pong", true);
        j_set_string(r.obj(), "version", LIVEWALL_VERSION);
        j_set_int(r.obj(), "pid", static_cast<int64_t>(getpid()));
        return r;
    }
    if (cmd == "status") return status_json();
    JDoc reply = JDoc::object();
    JsonObject* ro = reply.obj();
    j_set_bool(ro, "ok", true);
    bool notify = true;
    if (cmd == "apply") {
        op_apply(req, ro);
    } else if (cmd == "next") {
        op_advance(req, ro, 1);
    } else if (cmd == "prev") {
        op_advance(req, ro, -1);
    } else if (cmd == "pause") {
        user_paused_ = true;
        apply_pause_states();
        j_set_bool(ro, "paused", true);
    } else if (cmd == "resume") {
        user_paused_ = false;
        apply_pause_states();
        j_set_bool(ro, "paused", false);
    } else if (cmd == "screensaver") {
        op_screensaver(req, ro);
    } else if (cmd == "playlists") {
        op_playlists(req, ro);
        notify = false;
    } else if (cmd == "playlist_upsert") {
        op_upsert_playlist(req, ro);
    } else if (cmd == "playlist_delete") {
        op_delete_playlist(req, ro);
    } else if (cmd == "play_playlist") {
        op_play_playlist(req, ro);
    } else if (cmd == "update_settings") {
        op_update_settings(req, ro);
    } else if (cmd == "set_wallpaper_setting") {
        op_set_wallpaper_setting(req, ro);
    } else if (cmd == "reset_wallpaper_settings") {
        std::string wid = req_str(req, "wallpaper");
        library_.require(wid);
        store_.reset_wallpaper_settings(wid);
        reload_windows_for_wallpaper(wid);
        apply_pause_states();
        j_set_bool(ro, "reset", true);
    } else if (cmd == "delete_wallpaper") {
        op_delete_wallpaper(req, ro);
    } else if (cmd == "import") {
        op_import(req, ro, false);
    } else if (cmd == "import_folder") {
        op_import(req, ro, true);
    } else if (cmd == "export") {
        op_export(req, ro);
        notify = false;
    } else if (cmd == "save_scene") {
        op_save_scene(req, ro);
    } else if (cmd == "refresh_library") {
        op_refresh_library(req, ro);
    } else if (cmd == "get_scene") {
        op_get_scene(req, ro);
        notify = false;
    } else if (cmd == "quit") {
        j_set_bool(ro, "quitting", true);
        notify = false;
    } else {
        throw Error("unknown command: " + cmd);
    }
    if (notify) broadcast_state();
    return reply;
}

JDoc Engine::status_json() const {
    JDoc doc = JDoc::object();
    JsonObject* o = doc.obj();
    j_set_bool(o, "ok", true);
    j_set_string(o, "version", LIVEWALL_VERSION);
    j_set_int(o, "pid", static_cast<int64_t>(getpid()));
    j_set_int(o, "now", static_cast<int64_t>(std::time(nullptr)));
    j_set_bool(o, "paused", screensaver_active_ || user_paused_ || activity_paused_);
    j_set_bool(o, "user_paused", user_paused_);
    j_set_bool(o, "activity_paused", activity_paused_);
    j_set_bool(o, "screensaver_active", screensaver_active_);
    j_set_bool(o, "screensaver_manual", screensaver_manual_);
    j_set_string(o, "pause_reason", pause_reason_);
    j_set_int(o, "idle_ms", idle_ms_);
    j_set_bool(o, "simulated_layout", fixed_layout_);

    JsonNode* mons = jn_array();
    for (const auto& m : monitors_) j_arr_add_node(json_node_get_array(mons), m.to_json_node());
    j_set_node(o, "monitors", mons);

    JsonNode* assigns = jn_object();
    JsonObject* ao = json_node_get_object(assigns);
    for (const auto& [mid, a] : store_.state.assignments) {
        JsonNode* an = jn_object();
        JsonObject* aoo = json_node_get_object(an);
        if (a.wallpaper) j_set_string(aoo, "wallpaper", *a.wallpaper); else j_set_null(aoo, "wallpaper");
        if (a.playlist) j_set_string(aoo, "playlist", *a.playlist); else j_set_null(aoo, "playlist");
        j_set_node(ao, mid.c_str(), an);
    }
    j_set_node(o, "assignments", assigns);

    JsonNode* pls = playlists_to_json(store_.playlists()).release();
    j_set_node(o, "playlists", pls);
    j_set_node(o, "settings", settings_to_json(store_.settings).release());

    JsonNode* di = jn_object();
    JsonObject* dio = json_node_get_object(di);
    j_set_bool(dio, "enabled", store_.settings.desktop_icons);
    j_set_string(dio, "dir", icons_.dir().string());
    j_set_int(dio, "count", static_cast<int64_t>(icons_.items().size()));
    j_set_bool(dio, "replaced_xfdesktop", replaced_xfdesktop_);
    j_set_node(o, "desktop_icons", di);
    j_set_string(o, "desktop_dir", icons_.dir().string());
    j_set_int(o, "desktop_item_count", static_cast<int64_t>(icons_.items().size()));

    JsonNode* wss = jn_object();
    JsonObject* wso = json_node_get_object(wss);
    for (const auto& [wid, vals] : store_.state.wallpaper_settings) {
        JsonNode* vn = jn_object();
        JsonObject* vo = json_node_get_object(vn);
        for (const auto& [k, v] : vals) j_set_node(vo, k.c_str(), setting_value_to_node(v));
        j_set_node(wso, wid.c_str(), vn);
    }
    j_set_node(o, "wallpaper_settings", wss);

    JsonNode* wins = jn_object();
    JsonObject* wo = json_node_get_object(wins);
    JsonNode* current = jn_object();
    JsonObject* co = json_node_get_object(current);
    for (const auto& m : monitors_) {
        auto it = windows_.find(m.id);
        if (it == windows_.end()) continue;
        j_set_node(wo, m.id.c_str(), it->second->window_info_json());
        JsonNode* cn = jn_object();
        JsonObject* cno = json_node_get_object(cn);
        Assignment a = store_.get_assignment(m.id);
        if (a.wallpaper) {
            j_set_string(cno, "wallpaper", *a.wallpaper);
            if (const Wallpaper* w = library_.get(*a.wallpaper)) {
                j_set_string(cno, "title", w->project.title);
                j_set_string(cno, "type", w->project.type);
            }
        }
        if (a.playlist) j_set_string(cno, "playlist", *a.playlist); else j_set_null(cno, "playlist");
        j_set_string(cno, "mode", it->second->view().mode());
        j_set_bool(cno, "loaded", it->second->view().loaded());
        auto due = next_due_.find(m.id);
        if (due != next_due_.end()) j_set_double(cno, "next_in", std::max(0.0, due->second - now_sec()));
        j_set_node(co, m.id.c_str(), cn);
    }
    j_set_node(o, "windows", wins);
    j_set_node(o, "current", current);

    JsonNode* saver = jn_object();
    JsonObject* so = json_node_get_object(saver);
    j_set_bool(so, "active", screensaver_active_);
    j_set_bool(so, "manual", screensaver_manual_);
    if (screensaver_active_) j_set_string(so, "wallpaper", saver_current_); else j_set_null(so, "wallpaper");
    j_set_double(so, "interval", screensaver_interval());
    JsonNode* swins = jn_object();
    JsonObject* swo = json_node_get_object(swins);
    for (const auto& [mid, win] : saver_windows_) j_set_node(swo, mid.c_str(), win->window_info_json());
    j_set_node(so, "windows", swins);
    j_set_node(o, "screensaver", saver);

    JsonNode* aw = jn_object();
    JsonObject* awo = json_node_get_object(aw);
    j_set_bool(awo, "valid", active_window_.valid);
    j_set_int(awo, "pid", active_window_.pid);
    j_set_string(awo, "name", active_window_.name);
    j_set_string(awo, "wm_class", active_window_.wm_class);
    j_set_string(awo, "type", active_window_.type);
    j_set_bool(awo, "fullscreen", active_window_.fullscreen);
    j_set_bool(awo, "is_own", active_window_.is_own);
    j_set_bool(awo, "is_desktop", active_window_.is_desktop);
    j_set_int(awo, "x", active_window_.x);
    j_set_int(awo, "y", active_window_.y);
    j_set_int(awo, "width", active_window_.width);
    j_set_int(awo, "height", active_window_.height);
    j_set_node(o, "active_window", aw);

    JsonNode* lib_errs = jn_array();
    for (const auto& e : library_.errors()) j_arr_add_string(json_node_get_array(lib_errs), e);
    j_set_node(o, "library_errors", lib_errs);
    JsonNode* rt_errs = jn_array();
    for (const auto& e : runtime_errors_) j_arr_add_string(json_node_get_array(rt_errs), e);
    j_set_node(o, "runtime_errors", rt_errs);
    return doc;
}

} // namespace lw::engine
