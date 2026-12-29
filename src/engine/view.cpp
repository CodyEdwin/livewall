#include "view.h"

#include "core/render.h"
#include "core/util.h"
#include "generated/assets.inc"

#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <jsc/jsc.h>

#include <algorithm>
#include <cstring>
#include <memory>

namespace lw::engine {

namespace {

struct JsPending {
    WallpaperView* self;
    WallpaperView::StringCb cb;
    std::shared_ptr<bool> alive;
    uint64_t generation;
};

struct SnapshotPending {
    WallpaperView::StringCb cb;
};

cairo_status_t png_stream_write(void* closure, const unsigned char* data, unsigned int length) {
    auto* out = static_cast<std::string*>(closure);
    out->append(reinterpret_cast<const char*>(data), length);
    return CAIRO_STATUS_SUCCESS;
}

} // namespace

WebKitWebContext* WallpaperView::shared_context() {
    static WebKitWebContext* ctx = nullptr;
    if (!ctx) {
        // Memory-trimming defaults for wallpaper pages: no resource cache, and a
        // bounded WebProcess heap that releases memory above its thresholds.
        WebKitMemoryPressureSettings* mp = webkit_memory_pressure_settings_new();
        webkit_memory_pressure_settings_set_memory_limit(mp, 256);
        webkit_memory_pressure_settings_set_conservative_threshold(mp, 0.45);
        webkit_memory_pressure_settings_set_strict_threshold(mp, 0.70);
        webkit_memory_pressure_settings_set_kill_threshold(mp, 0.0);
        webkit_memory_pressure_settings_set_poll_interval(mp, 5.0);
        webkit_website_data_manager_set_memory_pressure_settings(mp);
        WebKitWebsiteDataManager* dm = webkit_website_data_manager_new_ephemeral();
        ctx = WEBKIT_WEB_CONTEXT(g_object_new(WEBKIT_TYPE_WEB_CONTEXT, "website-data-manager", dm,
                                              "memory-pressure-settings", mp, nullptr));
        g_object_unref(dm);
        webkit_memory_pressure_settings_free(mp);
        webkit_web_context_set_cache_model(ctx, WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);
    }
    return ctx;
}

WallpaperView::WallpaperView(bool interactive, bool hardware_acceleration, bool muted)
    : interactive_(interactive), hardware_acceleration_(hardware_acceleration), muted_(muted) {
    overlay_ = gtk_overlay_new();
    g_object_ref_sink(overlay_); // own a reference so the view can outlive reparenting
    gtk_widget_set_hexpand(overlay_, TRUE);
    gtk_widget_set_vexpand(overlay_, TRUE);
    static_area_ = gtk_drawing_area_new();
    gtk_widget_set_hexpand(static_area_, TRUE);
    gtk_widget_set_vexpand(static_area_, TRUE);
    g_signal_connect(static_area_, "draw", G_CALLBACK(on_static_draw), this);
    gtk_container_add(GTK_CONTAINER(overlay_), static_area_);
    gtk_widget_show(static_area_);
    gtk_widget_show(overlay_);
}

WallpaperView::~WallpaperView() {
    shutdown();
    if (overlay_) {
        // Drop our own reference. If the overlay is still parented, the parent
        // keeps it alive; if the window was already destroyed, this finalizes it.
        g_object_unref(overlay_);
        overlay_ = nullptr;
    }
}

void WallpaperView::shutdown() {
    if (alive_) *alive_ = false;
    mode_ = "idle";
    destroy_webview();
    if (static_pixbuf_) {
        g_object_unref(static_pixbuf_);
        static_pixbuf_ = nullptr;
    }
    spec_ = render::RenderSpec{};
}

void WallpaperView::destroy_webview() {
    WebKitWebView* wv = webview_;
    webview_ = nullptr;
    loading_ = false;
    // Invalidate async JS callbacks belonging to the old web view.
    ++js_generation_;
    if (!wv) return;
    g_object_ref(wv);
    webkit_web_view_stop_loading(wv);
    if (overlay_ && gtk_widget_get_parent(GTK_WIDGET(wv)) == overlay_) {
        gtk_container_remove(GTK_CONTAINER(overlay_), GTK_WIDGET(wv));
    }
    gtk_widget_destroy(GTK_WIDGET(wv));
    g_object_unref(wv);
}

void WallpaperView::set_thumbnail(const std::string& path) {
    if (static_pixbuf_) {
        g_object_unref(static_pixbuf_);
        static_pixbuf_ = nullptr;
    }
    if (!path.empty()) {
        GError* err = nullptr;
        GdkPixbuf* pb = gdk_pixbuf_new_from_file(path.c_str(), &err);
        if (err) g_error_free(err);
        static_pixbuf_ = pb;
    }
    if (static_area_) gtk_widget_queue_draw(static_area_);
}

gboolean WallpaperView::on_static_draw(GtkWidget* widget, cairo_t* cr, gpointer data) {
    auto* self = static_cast<WallpaperView*>(data);
    int w = gtk_widget_get_allocated_width(widget);
    int h = gtk_widget_get_allocated_height(widget);
    if (w <= 1 || h <= 1) return FALSE;
    cairo_set_source_rgb(cr, 0.024, 0.031, 0.055);
    cairo_paint(cr);
    if (self && self->static_pixbuf_) {
        GdkPixbuf* pb = self->static_pixbuf_;
        int pw = gdk_pixbuf_get_width(pb), ph = gdk_pixbuf_get_height(pb);
        if (pw > 0 && ph > 0) {
            double scale = std::max(static_cast<double>(w) / pw, static_cast<double>(h) / ph);
            double dw = pw * scale, dh = ph * scale;
            double ox = (w - dw) / 2.0, oy = (h - dh) / 2.0;
            cairo_save(cr);
            cairo_rectangle(cr, 0, 0, w, h);
            cairo_clip(cr);
            cairo_translate(cr, ox, oy);
            cairo_scale(cr, scale, scale);
            gdk_cairo_set_source_pixbuf(cr, pb, 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
            cairo_paint(cr);
            cairo_restore(cr);
            return FALSE;
        }
    }
    cairo_pattern_t* grad = cairo_pattern_create_linear(0, 0, w, h);
    cairo_pattern_add_color_stop_rgb(grad, 0, 0.05, 0.07, 0.16);
    cairo_pattern_add_color_stop_rgb(grad, 1, 0.22, 0.13, 0.42);
    cairo_set_source(cr, grad);
    cairo_paint(cr);
    cairo_pattern_destroy(grad);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.55);
    double size = std::max(12.0, std::min(w, h) * 0.07);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, size);
    cairo_text_extents_t ext;
    cairo_text_extents(cr, "LIVEWALL", &ext);
    cairo_move_to(cr, (w - ext.width) / 2 - ext.x_bearing, (h + ext.height) / 2 - size * 0.3);
    cairo_show_text(cr, "LIVEWALL");
    return FALSE;
}

WebKitWebView* WallpaperView::make_webview(const render::RenderSpec& spec) {
    WebKitWebView* wv = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", shared_context(), "is-muted",
                                                     muted_ ? TRUE : FALSE, nullptr));
    WebKitSettings* s = webkit_web_view_get_settings(wv);
    bool needs_media = (spec.kind == "video" || spec.kind == "web");
    webkit_settings_set_enable_javascript(s, TRUE);
    webkit_settings_set_enable_media(s, needs_media ? TRUE : FALSE);
    webkit_settings_set_media_playback_requires_user_gesture(s, FALSE);
    webkit_settings_set_media_playback_allows_inline(s, TRUE);
    webkit_settings_set_allow_file_access_from_file_urls(s, TRUE);
    webkit_settings_set_allow_universal_access_from_file_urls(s, FALSE);
    webkit_settings_set_javascript_can_open_windows_automatically(s, FALSE);
    webkit_settings_set_enable_developer_extras(s, FALSE);
    webkit_settings_set_enable_smooth_scrolling(s, FALSE);
    webkit_settings_set_enable_page_cache(s, FALSE);
    webkit_settings_set_enable_html5_local_storage(s, FALSE);
    webkit_settings_set_enable_html5_database(s, FALSE);
    webkit_settings_set_enable_webgl(s, TRUE);
    webkit_settings_set_enable_webaudio(s, needs_media ? TRUE : FALSE);
    webkit_settings_set_javascript_can_access_clipboard(s, FALSE);
    webkit_settings_set_enable_media_stream(s, FALSE);
    webkit_settings_set_enable_mediasource(s, needs_media ? TRUE : FALSE);
    webkit_settings_set_enable_encrypted_media(s, FALSE);
    webkit_settings_set_enable_media_capabilities(s, FALSE);
    webkit_settings_set_enable_webrtc(s, FALSE);
    webkit_settings_set_enable_mock_capture_devices(s, FALSE);
    webkit_settings_set_hardware_acceleration_policy(
        s, hardware_acceleration_ ? WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS : WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
    GdkRGBA bg{0.02, 0.025, 0.04, 1.0};
    webkit_web_view_set_background_color(wv, &bg);

    WebKitUserContentManager* ucm = webkit_web_view_get_user_content_manager(wv);
    if (!spec.bootstrap_js.empty()) {
        WebKitUserScript* us = webkit_user_script_new(spec.bootstrap_js.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                      WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
        webkit_user_content_manager_add_script(ucm, us);
        webkit_user_script_unref(us);
    }
    if (icons_allowed_) {
        WebKitUserScript* ds = webkit_user_script_new(kDesktopIconsJs, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                      WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
        webkit_user_content_manager_add_script(ucm, ds);
        webkit_user_script_unref(ds);
        g_signal_connect(ucm, "script-message-received::livewallDesktop", G_CALLBACK(on_desktop_script_message), this);
        webkit_user_content_manager_register_script_message_handler(ucm, "livewallDesktop");
    }
    if (on_drop_ && interactive_) configure_drop(wv);
    g_signal_connect(wv, "load-changed", G_CALLBACK(on_load_changed), this);
    g_signal_connect(wv, "load-failed", G_CALLBACK(on_load_failed), this);
    g_signal_connect(wv, "web-process-terminated", G_CALLBACK(on_process_terminated), this);
    g_signal_connect(wv, "create", G_CALLBACK(on_create), this);
    g_signal_connect(wv, "decide-policy", G_CALLBACK(on_decide_policy), this);
    g_signal_connect(wv, "permission-request", G_CALLBACK(on_permission_request), this);
    g_signal_connect(wv, "script-dialog", G_CALLBACK(on_script_dialog), this);
    return wv;
}

void WallpaperView::load_spec(const render::RenderSpec& spec, const std::string& thumbnail_path,
                              const std::string& wallpaper_id) {
    spec_ = spec;
    thumbnail_path_ = thumbnail_path;
    wallpaper_id_ = wallpaper_id;
    set_thumbnail(thumbnail_path);
    if (mode_ == "idle") mode_ = "playing";
    ++load_count_;
    loaded_ = false;
    loading_ = false;
    ready_emitted_ = false;
    allow_navigation_ = false;
    errors_.clear();
    last_debug_json_.clear();
    destroy_webview();
    if (mode_ == "stopped") {
        if (static_area_) gtk_widget_show(static_area_);
        emit_ready();
        return;
    }
    if (static_area_) gtk_widget_show(static_area_);
    WebKitWebView* wv = make_webview(spec);
    webview_ = wv;
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay_), GTK_WIDGET(wv));
    gtk_overlay_set_overlay_pass_through(GTK_OVERLAY(overlay_), GTK_WIDGET(wv), interactive_ ? FALSE : TRUE);
    gtk_widget_show(GTK_WIDGET(wv));
    loading_ = true;
    allow_navigation_ = true;
    if (spec.mode == "html") {
        webkit_web_view_load_html(wv, spec.html.c_str(), spec.base_uri.empty() ? nullptr : spec.base_uri.c_str());
    } else {
        webkit_web_view_load_uri(wv, spec.uri.c_str());
    }
}

bool WallpaperView::load_wallpaper(const Wallpaper& wall, const std::map<std::string, SettingValue>& stored_settings,
                                   int fps, bool mute_video) {
    try {
        render::RenderSpec spec = render::build_spec(wall, stored_settings, fps, mute_video);
        auto thumb = wall.thumbnail_path();
        load_spec(spec, thumb ? thumb->string() : "", wall.id);
        return true;
    } catch (const std::exception& exc) {
        errors_ = {exc.what()};
        std::string msg = exc.what();
        wallpaper_id_ = wall.id;
        spec_ = render::RenderSpec{};
        auto thumb = wall.thumbnail_path();
        thumbnail_path_ = thumb ? thumb->string() : "";
        set_thumbnail(thumbnail_path_);
        destroy_webview();
        if (static_area_) gtk_widget_show(static_area_);
        emit_ready();
        if (on_error_) on_error_(this, msg);
        return false;
    }
}

void WallpaperView::load_scene(const std::string& scene_json, JsonObject* settings_obj, const std::string& base_uri,
                               int fps, const std::string& title, bool validate, const std::string& thumbnail_path) {
    try {
        render::RenderSpec spec = render::scene_spec(scene_json, settings_obj, base_uri, fps, title, validate);
        load_spec(spec, thumbnail_path, "");
    } catch (const std::exception& exc) {
        fail(std::string("invalid scene: ") + exc.what());
    }
}

void WallpaperView::emit_ready() {
    if (ready_emitted_) return;
    ready_emitted_ = true;
    if (on_ready_) on_ready_(this);
}

void WallpaperView::fail(const std::string& message) {
    loading_ = false;
    errors_.push_back(message);
    if (static_area_) gtk_widget_show(static_area_);
    if (webview_) gtk_widget_hide(GTK_WIDGET(webview_));
    if (on_error_) on_error_(this, message);
    emit_ready();
}

void WallpaperView::on_load_changed(WebKitWebView* wv, WebKitLoadEvent event, gpointer data) {
    auto* self = static_cast<WallpaperView*>(data);
    if (!self || wv != self->webview_) return;
    if (event == WEBKIT_LOAD_FINISHED) {
        self->loading_ = false;
        self->loaded_ = true;
        self->allow_navigation_ = false;
        if (self->mode_ == "playing") {
            if (self->static_area_) gtk_widget_hide(self->static_area_);
            gtk_widget_show(GTK_WIDGET(wv));
            self->push_mute_js();
            if (self->icons_allowed_) self->push_desktop_icons_js();
        } else if (self->mode_ == "paused") {
            self->apply_pause_now();
            if (self->icons_allowed_) self->push_desktop_icons_js();
        }
        self->emit_ready();
    }
}

gboolean WallpaperView::on_load_failed(WebKitWebView* wv, WebKitLoadEvent event, gchar* uri, GError* error, gpointer data) {
    auto* self = static_cast<WallpaperView*>(data);
    if (!self || wv != self->webview_) return FALSE;
    if (error && error->domain == G_IO_ERROR && error->code == G_IO_ERROR_CANCELLED) return FALSE;
    self->fail(std::string("failed to load ") + (uri ? uri : "?") + ": " + (error ? error->message : "error"));
    return TRUE;
}

void WallpaperView::on_process_terminated(WebKitWebView* wv, WebKitWebProcessTerminationReason reason, gpointer data) {
    auto* self = static_cast<WallpaperView*>(data);
    if (!self || wv != self->webview_) return;
    self->fail("web process terminated");
}

GtkWidget* WallpaperView::on_create(WebKitWebView* wv, gpointer data) {
    (void)wv;
    (void)data;
    return nullptr;
}

gboolean WallpaperView::on_decide_policy(WebKitWebView* wv, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type,
                                         gpointer data) {
    auto* self = static_cast<WallpaperView*>(data);
    if (!self || wv != self->webview_) return FALSE;
    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
        if (self->allow_navigation_) {
            self->allow_navigation_ = false;
            return FALSE;
        }
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    return FALSE;
}

gboolean WallpaperView::on_permission_request(WebKitWebView* wv, WebKitPermissionRequest* request, gpointer data) {
    (void)wv;
    (void)data;
    webkit_permission_request_deny(request);
    return TRUE;
}

gboolean WallpaperView::on_script_dialog(WebKitWebView* wv, WebKitScriptDialog* dialog, gpointer data) {
    (void)wv;
    (void)dialog;
    (void)data;
    return TRUE;
}

void WallpaperView::on_desktop_script_message(WebKitUserContentManager* ucm, WebKitJavascriptResult* result,
                                              gpointer data) {
    (void)ucm;
    auto* self = static_cast<WallpaperView*>(data);
    if (!self || !result || !self->on_desktop_message_) return;
    JSCValue* value = webkit_javascript_result_get_js_value(result);
    if (!value) return;
    gchar* text = jsc_value_to_string(value);
    if (!text) return;
    std::string msg = text;
    g_free(text);
    self->on_desktop_message_(msg);
}

void WallpaperView::set_desktop_icons(bool enabled, const std::string& payload_json) {
    icons_enabled_ = enabled;
    if (!payload_json.empty()) icons_payload_ = payload_json;
    push_desktop_icons_js();
}

void WallpaperView::push_desktop_icons_js() {
    if (!icons_allowed_ || !webview_) return;
    if (icons_enabled_) {
        run_js("window.__livewallDesktopIconsSet && window.__livewallDesktopIconsSet(true, " +
               json_string_escape(icons_payload_) + ")");
    } else {
        run_js("window.__livewallDesktopIconsSet && window.__livewallDesktopIconsSet(false, null)");
    }
}

void WallpaperView::configure_drop(WebKitWebView* wv) {
    if (!wv) return;
    GtkTargetEntry targets[] = {{const_cast<gchar*>("text/uri-list"), 0, 0}};
    gtk_drag_dest_set(GTK_WIDGET(wv), GTK_DEST_DEFAULT_ALL, targets, G_N_ELEMENTS(targets), GDK_ACTION_COPY);
    g_signal_connect(wv, "drag-data-received", G_CALLBACK(on_drag_data_received), this);
}

void WallpaperView::set_drop_callback(DropCb cb) {
    on_drop_ = std::move(cb);
    if (on_drop_ && interactive_ && webview_) configure_drop(webview_);
}

void WallpaperView::on_drag_data_received(GtkWidget* widget, GdkDragContext* context, gint x, gint y,
                                          GtkSelectionData* selection, guint info, guint time, gpointer data) {
    (void)x;
    (void)y;
    (void)info;
    auto* self = static_cast<WallpaperView*>(data);
    std::vector<std::string> paths;
    gchar** uris = gtk_selection_data_get_uris(selection);
    for (int i = 0; uris && uris[i]; ++i) {
        if (!starts_with(uris[i], "file://")) continue;
        GError* err = nullptr;
        gchar* filename = g_filename_from_uri(uris[i], nullptr, &err);
        if (filename) {
            paths.emplace_back(filename);
            g_free(filename);
        }
        if (err) g_error_free(err);
    }
    if (uris) g_strfreev(uris);
    bool accepted = false;
    if (!paths.empty() && self && self->on_drop_) {
        self->on_drop_(paths);
        accepted = true;
    }
    gtk_drag_finish(context, accepted ? TRUE : FALSE, FALSE, time);
    // Stop WebKit's default handler so dropped files never navigate the wallpaper page.
    g_signal_stop_emission_by_name(widget, "drag-data-received");
}

void WallpaperView::run_js(const std::string& script, StringCb cb) {
    WebKitWebView* wv = webview_;
    if (!wv) {
        if (cb) cb("");
        return;
    }
    auto* pending = new JsPending{this, std::move(cb), alive_, js_generation_};
    webkit_web_view_evaluate_javascript(
        wv, script.c_str(), -1, nullptr, nullptr, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
            auto* p = static_cast<JsPending*>(user_data);
            // Drop callbacks if the view was destroyed or the web view was replaced
            // while this script was still running (avoids stale debug data).
            if (!p->alive || !*p->alive || p->generation != p->self->js_generation_) {
                delete p;
                return;
            }
            std::string value;
            GError* err = nullptr;
            JSCValue* jv = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), res, &err);
            if (jv) {
                if (!jsc_value_is_undefined(jv) && !jsc_value_is_null(jv)) {
                    gchar* s = jsc_value_to_string(jv);
                    if (s) {
                        value = s;
                        g_free(s);
                    }
                }
                g_object_unref(jv);
            }
            if (err) g_error_free(err);
            if (!*p->alive || p->generation != p->self->js_generation_) {
                delete p;
                return;
            }
            if (p->cb) p->cb(value);
            delete p;
        },
        pending);
}

void WallpaperView::query_debug(StringCb cb) {
    StringCb forward = std::move(cb);
    run_js("(function(){var d=(window.__livewallDebug?window.__livewallDebug():{type:'unknown'});"
           "if(window.__livewallDesktopIconsDebug){try{d.desktopIcons=window.__livewallDesktopIconsDebug();}catch(e){}}"
           "return JSON.stringify(d);})()",
           [this, forward](const std::string& value) {
               if (!value.empty()) last_debug_json_ = value;
               if (forward) forward(value);
           });
}

void WallpaperView::take_snapshot_png(StringCb cb) {
    WebKitWebView* wv = webview_;
    if (!wv || !loaded_) {
        if (cb) cb("");
        return;
    }
    auto* pending = new SnapshotPending{std::move(cb)};
    webkit_web_view_get_snapshot(
        wv, WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
            auto* p = static_cast<SnapshotPending*>(user_data);
            std::string out;
            GError* err = nullptr;
            cairo_surface_t* surface = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(source), res, &err);
            if (surface) {
                cairo_surface_write_to_png_stream(surface, png_stream_write, &out);
                cairo_surface_destroy(surface);
            }
            if (err) g_error_free(err);
            if (p->cb) p->cb(out);
            delete p;
        },
        pending);
}

void WallpaperView::push_mute_js() {
    run_js(std::string("window.__livewallSetMuted && window.__livewallSetMuted(") + (muted_ ? "true" : "false") + ")");
}

void WallpaperView::set_muted(bool muted) {
    muted_ = muted;
    if (webview_) webkit_web_view_set_is_muted(webview_, muted_ ? TRUE : FALSE);
    push_mute_js();
}

void WallpaperView::apply_pause_now() {
    run_js("window.__livewallSetPaused && window.__livewallSetPaused(true)");
    if (!webview_) {
        if (static_area_) gtk_widget_show(static_area_);
        return;
    }
    if (spec_.native_pause) {
        gtk_widget_show(GTK_WIDGET(webview_));
        if (static_area_) gtk_widget_hide(static_area_);
    } else {
        gtk_widget_hide(GTK_WIDGET(webview_));
        if (static_area_) gtk_widget_show(static_area_);
    }
}

void WallpaperView::pause(const std::string& action) {
    if (action == "stop") {
        if (mode_ == "stopped") return;
        mode_ = "stopped";
        destroy_webview();
        if (static_area_) gtk_widget_show(static_area_);
        return;
    }
    if (mode_ == "stopped" || mode_ == "paused") return;
    mode_ = "paused";
    if (webview_ && loaded_) apply_pause_now();
}

void WallpaperView::resume() {
    if (mode_ == "playing") return;
    if (mode_ == "stopped" || !webview_) {
        mode_ = "playing";
        if (!spec_.kind.empty()) {
            render::RenderSpec spec = spec_;
            load_spec(spec, thumbnail_path_, wallpaper_id_);
        }
        return;
    }
    mode_ = "playing";
    if (static_area_) gtk_widget_hide(static_area_);
    gtk_widget_show(GTK_WIDGET(webview_));
    run_js("window.__livewallSetPaused && window.__livewallSetPaused(false)");
    push_mute_js();
}

} // namespace lw::engine
