// Desktop / screensaver window hosting a WallpaperView on one monitor.
#pragma once

#include "monitors.h"
#include "view.h"

#include <gtk/gtk.h>

#include <functional>
#include <string>
#include <vector>

namespace lw::engine {

class WallpaperWindow {
public:
    WallpaperWindow(const Monitor& monitor, bool screensaver, bool hardware_acceleration, int max_fps, bool muted);
    ~WallpaperWindow();
    WallpaperWindow(const WallpaperWindow&) = delete;
    WallpaperWindow& operator=(const WallpaperWindow&) = delete;

    GtkWidget* widget() const { return window_; }
    WallpaperView& view() { return view_; }
    GtkWindow* gtk_window() const { return GTK_WINDOW(window_); }
    const Monitor& monitor() const { return monitor_; }
    bool is_screensaver() const { return screensaver_; }
    void set_monitor(const Monitor& m);
    void show();
    void hide();
    bool visible() const;
    JsonNode* window_info_json() const;
    void set_keep_above(bool above);

    // Drag-and-drop of file URIs onto the desktop window (desktop windows only).
    using DropCb = std::function<void(const std::vector<std::string>&)>;
    void set_drop_callback(DropCb cb);

private:
    GtkWidget* window_ = nullptr;
    WallpaperView view_;
    Monitor monitor_;
    bool screensaver_ = false;
    DropCb on_drop_;

    void apply_geometry(bool initial);
    void schedule_enforce(unsigned delay_ms);
    static gboolean on_delete(GtkWidget* widget, GdkEvent* event, gpointer data);
    static gboolean on_map(GtkWidget* widget, GdkEvent* event, gpointer data);
    static gboolean on_enforce_timeout(gpointer data);
    static void on_enforce_unref(gpointer data);
    static void on_drag_data_received(GtkWidget* widget, GdkDragContext* context, gint x, gint y,
                                      GtkSelectionData* selection, guint info, guint time, gpointer data);
};

} // namespace lw::engine
