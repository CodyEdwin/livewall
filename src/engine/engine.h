// LiveWall engine: owns windows, assignments, playlists, timers, activity and
// screensaver state. Usable directly from tests or driven by the daemon.
#pragma once

#include "activity.h"
#include "core/ipc.h"
#include "core/library.h"
#include "core/models.h"
#include "core/state.h"
#include "desktop_icons.h"
#include "monitors.h"
#include "window.h"

#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace lw::engine {

class Engine {
public:
    Engine(const fs::path& layout_file = {}, const fs::path& config_dir = {}, const fs::path& builtin_dir = {},
           const fs::path& user_dir = {});
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void start();
    void shutdown();
    bool started() const { return started_; }

    // Command dispatch (ping/status/apply/playlists/settings/import/...).
    // Throws lw::Error with a user-facing message on invalid requests.
    JDoc handle_command(JsonObject* req);
    JDoc status_json() const;
    const Library& library() const { return library_; }
    Library& library() { return library_; }
    Store& store() { return store_; }
    const std::vector<Monitor>& monitors() const { return monitors_; }
    const std::vector<std::string>& runtime_errors() const { return runtime_errors_; }

    // Broadcast full state JSON when something user-visible changes.
    void set_state_listener(std::function<void(const std::string&)> cb) { state_listener_ = std::move(cb); }

    // Used by tests / direct control.
    bool enter_screensaver(bool manual);
    void leave_screensaver(bool notify = true);
    void refresh_activity();
    void run_periodic_tick(); // playlist rotation due check (also called by GLib timer)
    void refresh_monitors();
    bool screensaver_active() const { return screensaver_active_; }
    bool user_paused() const { return user_paused_; }
    bool activity_paused() const { return activity_paused_; }

private:
    fs::path layout_file_;
    bool fixed_layout_ = false;
    Store store_;
    Library library_;
    ActivityMonitor activity_;
    DesktopIcons icons_;
    bool replaced_xfdesktop_ = false;
    double last_xfdesktop_try_ = -1e9;
    std::string workarea_sig_;
    std::vector<Monitor> monitors_;
    std::map<std::string, std::unique_ptr<WallpaperWindow>> windows_;
    std::map<std::string, std::unique_ptr<WallpaperWindow>> saver_windows_;
    std::mt19937_64 rng_;

    bool started_ = false;
    bool user_paused_ = false;
    bool activity_paused_ = false;
    bool screensaver_active_ = false;
    bool screensaver_manual_ = false;
    bool saver_armed_ = false;
    std::string pause_reason_;
    ActiveWindow active_window_;
    long long idle_ms_ = -1;
    std::string saver_current_;
    double saver_due_ = 0.0;
    std::map<std::string, double> next_due_;
    std::map<std::string, double> load_started_;
    std::map<std::string, int> load_retries_;
    std::vector<std::string> runtime_errors_;

    guint tick_source_ = 0;
    guint activity_source_ = 0;
    guint debug_source_ = 0;
    guint monitors_source_ = 0;
    gulong monitor_added_handler_ = 0;
    gulong monitor_removed_handler_ = 0;
    std::function<void(const std::string&)> state_listener_;

    // timers
    static gboolean on_tick_cb(gpointer data);
    static gboolean on_activity_cb(gpointer data);
    static gboolean on_debug_cb(gpointer data);
    static gboolean on_monitors_changed_cb(gpointer data);
    static void on_gdk_monitor_signal(GdkDisplay* display, GdkMonitor* monitor, gpointer data);
    void debug_tick();
    void broadcast_state() const;

    // monitors / windows
    const Monitor* find_monitor(const std::string& id) const;
    const Monitor* primary_monitor() const;
    std::string primary_monitor_id() const;
    std::string fallback_wallpaper(const std::set<std::string>& exclude = {}) const;
    Assignment ensure_assignment(const Monitor& m);
    void display_monitor(const std::string& monitor_id, bool retry = false);
    void apply_pause_states();
    void reload_windows_for_wallpaper(const std::string& wallpaper_id);
    void recreate_windows();
    void sync_playlist_due(const std::string& playlist_id);

    // desktop icons / xfdesktop lifecycle
    void apply_desktop_icons_setting();
    void push_desktop_icons();
    void on_desktop_icons_changed();
    void handle_desktop_message(const std::string& message, GtkWindow* parent);
    void on_files_dropped(const std::vector<std::string>& paths);

    // operations
    std::vector<std::string> resolve_target_monitors(JsonObject* req) const;
    void op_apply(JsonObject* req, JsonObject* reply);
    void op_advance(JsonObject* req, JsonObject* reply, int direction);
    void op_play_playlist(JsonObject* req, JsonObject* reply);
    void op_upsert_playlist(JsonObject* req, JsonObject* reply);
    void op_delete_playlist(JsonObject* req, JsonObject* reply);
    void op_update_settings(JsonObject* req, JsonObject* reply);
    void op_set_wallpaper_setting(JsonObject* req, JsonObject* reply);
    void op_delete_wallpaper(JsonObject* req, JsonObject* reply);
    void op_import(JsonObject* req, JsonObject* reply, bool folder);
    void op_export(JsonObject* req, JsonObject* reply);
    void op_save_scene(JsonObject* req, JsonObject* reply);
    void op_playlists(JsonObject* req, JsonObject* reply);
    void op_screensaver(JsonObject* req, JsonObject* reply);
    void op_refresh_library(JsonObject* req, JsonObject* reply);
    void op_get_scene(JsonObject* req, JsonObject* reply);
    void advance_monitor(const std::string& monitor_id, int direction);
    bool rotate_due_playlists(double now);
    bool rotate_screensaver(double now);
    std::vector<std::string> screensaver_items() const;
    double screensaver_interval() const;
    void load_saver_wallpaper();
};

} // namespace lw::engine
