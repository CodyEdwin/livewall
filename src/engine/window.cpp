#include "window.h"

#include "core/util.h"

#include <gdk/gdkx.h>

#include <algorithm>

namespace lw::engine {

WallpaperWindow::WallpaperWindow(const Monitor& monitor, bool screensaver, bool hardware_acceleration, int max_fps,
                                 bool muted)
    : view_(true, hardware_acceleration, muted), monitor_(monitor), screensaver_(screensaver) {
    view_.set_desktop_icons_allowed(!screensaver_);
    window_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(GTK_WINDOW(window_), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(window_), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(window_), TRUE);
    gtk_window_set_title(GTK_WINDOW(window_), screensaver_ ? "LiveWall Screensaver" : "LiveWall");
    if (screensaver_) {
        gtk_window_set_keep_above(GTK_WINDOW(window_), TRUE);
        gtk_window_set_accept_focus(GTK_WINDOW(window_), TRUE);
        gtk_window_set_focus_on_map(GTK_WINDOW(window_), TRUE);
        gtk_window_set_type_hint(GTK_WINDOW(window_), GDK_WINDOW_TYPE_HINT_NORMAL);
    } else {
        gtk_window_set_keep_below(GTK_WINDOW(window_), TRUE);
        gtk_window_stick(GTK_WINDOW(window_));
        gtk_window_set_accept_focus(GTK_WINDOW(window_), FALSE);
        gtk_window_set_focus_on_map(GTK_WINDOW(window_), FALSE);
        gtk_window_set_type_hint(GTK_WINDOW(window_), GDK_WINDOW_TYPE_HINT_DESKTOP);
    }
    gtk_container_add(GTK_CONTAINER(window_), view_.widget());
    g_object_set_data(G_OBJECT(window_), "lw-self", this);
    g_signal_connect(window_, "delete-event", G_CALLBACK(on_delete), this);
    g_signal_connect(window_, "map-event", G_CALLBACK(on_map), this);
    apply_geometry(true);
    gtk_widget_show_all(window_);
    apply_geometry(false);
}

WallpaperWindow::~WallpaperWindow() {
    if (window_) {
        g_object_set_data(G_OBJECT(window_), "lw-self", nullptr);
        view_.shutdown();
        gtk_widget_destroy(window_);
        window_ = nullptr;
    }
}

gboolean WallpaperWindow::on_delete(GtkWidget* widget, GdkEvent* event, gpointer data) {
    (void)widget;
    (void)event;
    (void)data;
    return TRUE; // ignore Alt+F4 / WM delete
}

gboolean WallpaperWindow::on_map(GtkWidget* widget, GdkEvent* event, gpointer data) {
    (void)widget;
    (void)event;
    auto* self = static_cast<WallpaperWindow*>(data);
    if (!self) return FALSE;
    self->schedule_enforce(0);
    self->schedule_enforce(120);
    return FALSE;
}

void WallpaperWindow::schedule_enforce(unsigned delay_ms) {
    if (!window_) return;
    g_timeout_add_full(G_PRIORITY_HIGH, delay_ms, on_enforce_timeout, g_object_ref(window_), on_enforce_unref);
}

gboolean WallpaperWindow::on_enforce_timeout(gpointer data) {
    GtkWidget* w = static_cast<GtkWidget*>(data);
    auto* self = static_cast<WallpaperWindow*>(g_object_get_data(G_OBJECT(w), "lw-self"));
    if (self) self->apply_geometry(false);
    return G_SOURCE_REMOVE;
}

void WallpaperWindow::on_enforce_unref(gpointer data) {
    if (data) g_object_unref(data);
}

void WallpaperWindow::apply_geometry(bool initial) {
    int w = std::max(1, monitor_.width), h = std::max(1, monitor_.height);
    int x = monitor_.x, y = monitor_.y;
    if (initial) {
        gtk_window_set_default_size(GTK_WINDOW(window_), w, h);
        gtk_window_move(GTK_WINDOW(window_), x, y);
    } else {
        gtk_window_resize(GTK_WINDOW(window_), w, h);
        gtk_window_move(GTK_WINDOW(window_), x, y);
        GdkWindow* gw = gtk_widget_get_window(window_);
        if (gw) gdk_window_move_resize(gw, x, y, w, h);
    }
}

void WallpaperWindow::set_monitor(const Monitor& m) {
    if (m.x == monitor_.x && m.y == monitor_.y && m.width == monitor_.width && m.height == monitor_.height &&
        m.id == monitor_.id) {
        monitor_ = m;
        return;
    }
    monitor_ = m;
    apply_geometry(false);
}

void WallpaperWindow::show() {
    if (window_) gtk_widget_show(window_);
}

void WallpaperWindow::hide() {
    if (window_) gtk_widget_hide(window_);
}

bool WallpaperWindow::visible() const { return window_ && gtk_widget_get_visible(window_); }

void WallpaperWindow::set_keep_above(bool above) {
    if (window_) gtk_window_set_keep_above(GTK_WINDOW(window_), above ? TRUE : FALSE);
}

void WallpaperWindow::set_drop_callback(DropCb cb) {
    on_drop_ = std::move(cb);
    if (screensaver_ || !window_) return;
    GtkTargetEntry targets[] = {{const_cast<gchar*>("text/uri-list"), 0, 0}};
    gtk_drag_dest_set(window_, GTK_DEST_DEFAULT_ALL, targets, G_N_ELEMENTS(targets), GDK_ACTION_COPY);
    g_signal_connect(window_, "drag-data-received", G_CALLBACK(on_drag_data_received), this);
    view_.set_drop_callback(on_drop_);
}

void WallpaperWindow::on_drag_data_received(GtkWidget* widget, GdkDragContext* context, gint x, gint y,
                                            GtkSelectionData* selection, guint info, guint time, gpointer data) {
    (void)x;
    (void)y;
    (void)info;
    auto* self = static_cast<WallpaperWindow*>(data);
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
    g_signal_stop_emission_by_name(widget, "drag-data-received");
}

JsonNode* WallpaperWindow::window_info_json() const {
    JsonNode* n = jn_object();
    JsonObject* o = json_node_get_object(n);
    int x = monitor_.x, y = monitor_.y, w = monitor_.width, h = monitor_.height;
    GdkWindow* gw = window_ ? gtk_widget_get_window(window_) : nullptr;
    if (gw) {
        int ox = 0, oy = 0;
        gdk_window_get_origin(gw, &ox, &oy);
        int ww = gdk_window_get_width(gw), wh = gdk_window_get_height(gw);
        if (ww > 0 && wh > 0) {
            x = ox;
            y = oy;
            w = ww;
            h = wh;
        }
    }
    JsonNode* g = jn_object();
    JsonObject* go = json_node_get_object(g);
    j_set_int(go, "x", x);
    j_set_int(go, "y", y);
    j_set_int(go, "width", w);
    j_set_int(go, "height", h);
    j_set_node(o, "geometry", g);
    j_set_bool(o, "visible", visible());
    if (gw) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "0x%lx", static_cast<unsigned long>(gdk_x11_window_get_xid(gw)));
        j_set_string(o, "xid", buf);
    }
    j_set_string(o, "mode", view_.mode());
    j_set_bool(o, "loaded", view_.loaded());
    JsonNode* errs = jn_array();
    for (const auto& e : view_.errors()) j_arr_add_string(json_node_get_array(errs), e);
    j_set_node(o, "errors", errs);
    if (!view_.last_debug_json().empty()) {
        try {
            JDoc dbg = JDoc::parse(view_.last_debug_json(), "debug");
            j_set_node(o, "debug", dbg.release());
        } catch (const std::exception&) {
        }
    } else {
        j_set_null(o, "debug");
    }
    return n;
}

} // namespace lw::engine
