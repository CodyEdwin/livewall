// GTK/WebKit view rendering a RenderSpec on a desktop window or UI preview.
// Overlays a WebKitWebView on a static thumbnail painter.
#pragma once

#include "core/library.h"
#include "core/render.h"

#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace lw::engine {

class WallpaperView {
public:
    using ReadyCb = std::function<void(WallpaperView*)>;
    using ErrorCb = std::function<void(WallpaperView*, const std::string&)>;
    using StringCb = std::function<void(const std::string&)>;
    using DropCb = std::function<void(const std::vector<std::string>&)>;

    explicit WallpaperView(bool interactive = true, bool hardware_acceleration = true, bool muted = true);
    ~WallpaperView();
    WallpaperView(const WallpaperView&) = delete;
    WallpaperView& operator=(const WallpaperView&) = delete;

    GtkWidget* widget() const { return overlay_; }

    void set_ready_callback(ReadyCb cb) { on_ready_ = std::move(cb); }
    void set_error_callback(ErrorCb cb) { on_error_ = std::move(cb); }

    void load_spec(const render::RenderSpec& spec, const std::string& thumbnail_path = "",
                   const std::string& wallpaper_id = "");
    bool load_wallpaper(const Wallpaper& wall, const std::map<std::string, SettingValue>& stored_settings,
                        int fps = 60, bool mute_video = true);
    void load_scene(const std::string& scene_json, JsonObject* settings_obj, const std::string& base_uri,
                    int fps = 60, const std::string& title = "Preview", bool validate = true,
                    const std::string& thumbnail_path = "");

    void pause(const std::string& action = "pause");
    void resume();
    void set_muted(bool muted);
    void set_thumbnail(const std::string& path);

    void run_js(const std::string& script, StringCb cb = {});
    void query_debug(StringCb cb = {});
    void take_snapshot_png(StringCb cb);

    // Desktop icon overlay (only injected when allowed, i.e. normal desktop windows).
    void set_desktop_icons_allowed(bool allowed) { icons_allowed_ = allowed; }
    void set_desktop_icons(bool enabled, const std::string& payload_json);
    void set_desktop_message_callback(StringCb cb) { on_desktop_message_ = std::move(cb); }
    // Drag-and-drop of file URIs onto the interactive desktop surface.
    void set_drop_callback(DropCb cb);

    const std::string& mode() const { return mode_; }
    const std::string& last_debug_json() const { return last_debug_json_; }
    const std::vector<std::string>& errors() const { return errors_; }
    const std::string& wallpaper_id() const { return wallpaper_id_; }
    bool loaded() const { return loaded_; }
    bool loading() const { return loading_; }
    int load_count() const { return load_count_; }

    void shutdown();

private:
    GtkWidget* overlay_ = nullptr;
    GtkWidget* static_area_ = nullptr;
    WebKitWebView* webview_ = nullptr;
    GdkPixbuf* static_pixbuf_ = nullptr;

    render::RenderSpec spec_;
    std::string thumbnail_path_;
    std::string wallpaper_id_;
    std::string mode_ = "idle"; // idle | playing | paused | stopped
    bool interactive_ = true;
    bool hardware_acceleration_ = true;
    bool muted_ = true;
    bool icons_allowed_ = false;
    bool icons_enabled_ = false;
    std::string icons_payload_ = "{\"items\":[]}";
    bool loading_ = false;
    bool loaded_ = false;
    bool ready_emitted_ = false;
    bool allow_navigation_ = false;
    int load_count_ = 0;
    uint64_t js_generation_ = 0; // bumped whenever the current web view is replaced/destroyed
    std::vector<std::string> errors_;
    std::string last_debug_json_;
    // Async JS callbacks may complete after the view is destroyed; they hold a
    // copy of this flag and are dropped when it becomes false.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    ReadyCb on_ready_;
    ErrorCb on_error_;
    StringCb on_desktop_message_;
    DropCb on_drop_;

    static WebKitWebContext* shared_context();
    WebKitWebView* make_webview(const render::RenderSpec& spec);
    void destroy_webview();
    void emit_ready();
    void fail(const std::string& message);
    void apply_pause_now();
    void push_mute_js();
    void push_desktop_icons_js();
    void configure_drop(WebKitWebView* wv);

    // GTK / WebKit C callbacks
    static gboolean on_static_draw(GtkWidget* widget, cairo_t* cr, gpointer data);
    static void on_load_changed(WebKitWebView* wv, WebKitLoadEvent event, gpointer data);
    static gboolean on_load_failed(WebKitWebView* wv, WebKitLoadEvent event, gchar* uri, GError* error, gpointer data);
    static void on_process_terminated(WebKitWebView* wv, WebKitWebProcessTerminationReason reason, gpointer data);
    static GtkWidget* on_create(WebKitWebView* wv, gpointer data);
    static gboolean on_decide_policy(WebKitWebView* wv, WebKitPolicyDecision* decision,
                                     WebKitPolicyDecisionType type, gpointer data);
    static gboolean on_permission_request(WebKitWebView* wv, WebKitPermissionRequest* request, gpointer data);
    static gboolean on_script_dialog(WebKitWebView* wv, WebKitScriptDialog* dialog, gpointer data);
    static void on_desktop_script_message(WebKitUserContentManager* ucm, WebKitJavascriptResult* result, gpointer data);
    static void on_drag_data_received(GtkWidget* widget, GdkDragContext* context, gint x, gint y,
                                      GtkSelectionData* selection, guint info, guint time, gpointer data);
};

} // namespace lw::engine
