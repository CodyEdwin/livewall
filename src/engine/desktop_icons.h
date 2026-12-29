// Desktop icons: scanning the XDG Desktop directory, resolving themed icons,
// file actions (open/rename/trash/new folder/import), directory monitoring and
// xfdesktop lifecycle helpers. Rendering and input live in desktop-icons.js.
#pragma once

#include "core/util.h"

#include <gtk/gtk.h>

#include <functional>
#include <string>
#include <vector>

namespace lw::engine {

struct DesktopItem {
    int id = 0;
    std::string name;
    std::string path;      // absolute file path; empty for the Trash pseudo item
    std::string icon_uri;  // file:// URI for a themed/fallback icon
    std::string kind;      // file | folder | app | special
    std::string special;   // "" | home | trash
    bool is_dir = false;
};

struct DesktopResult {
    bool ok = false;
    std::string message;
};

// Space reserved on each edge of a monitor by desktop panels/docks (EWMH work area).
struct ScreenInsets {
    int top = 0;
    int left = 0;
    int right = 0;
    int bottom = 0;
};

class DesktopIcons {
public:
    explicit DesktopIcons(const fs::path& desktop_dir = {});
    ~DesktopIcons();
    DesktopIcons(const DesktopIcons&) = delete;
    DesktopIcons& operator=(const DesktopIcons&) = delete;

    const fs::path& dir() const { return dir_; }
    static fs::path resolve_desktop_dir();

    void refresh();
    const std::vector<DesktopItem>& items() const { return items_; }
    const DesktopItem* find_by_id(int id) const;
    const std::string& payload_json() const { return payload_; }
    std::string payload_json_with_insets(const ScreenInsets& inset) const;

    // Marker which on_change_ callbacks tell apart "just refreshed because the
    // filesystem changed" from an explicit refresh requested by the engine.
    bool handle_message(const std::string& message_json, GtkWindow* parent);
    DesktopResult open_item(const DesktopItem& item, GtkWindow* parent = nullptr) const;
    DesktopResult rename_item(const DesktopItem& item, const std::string& new_name);
    DesktopResult trash_item(const DesktopItem& item);
    DesktopResult create_folder(const std::string& name, fs::path* created = nullptr);
    int import_paths(const std::vector<fs::path>& sources, std::vector<std::string>* errors = nullptr);

    void prompt_rename(const DesktopItem& item, GtkWindow* parent);
    void prompt_new_folder(GtkWindow* parent);

    void set_change_callback(std::function<void()> cb) { on_change_ = std::move(cb); }
    void start_monitor();
    void stop_monitor();

    // Helpers (unit-tested without a display).
    static bool is_hidden_name(const std::string& name);
    static bool is_valid_entry_name(const std::string& name);
    static std::string unique_name(const fs::path& dir, const std::string& desired, bool is_dir = false,
                                   bool preserve_extension = true);
    static std::string unique_name_for_import(const fs::path& dir, const fs::path& src);
    // kind: file | folder | app | home | trash (or special, resolved from name).
    static std::string icon_uri_for(const fs::path& path, const std::string& name, const std::string& kind);
    static bool copy_recursive(const fs::path& src, const fs::path& dst, std::string* error = nullptr);
    static bool trash_file(const fs::path& path, std::string* error = nullptr);
    static std::string url_encode_path(const std::string& path);

private:
    fs::path dir_;
    std::vector<DesktopItem> items_;
    std::string payload_ = "{\"items\":[]}";
    std::function<void()> on_change_;
    GFileMonitor* monitor_ = nullptr;
    guint debounce_source_ = 0;

    std::string build_payload(int top = 0, int left = 0, int right = 0, int bottom = 0) const;
    static void on_dir_changed(GFileMonitor* monitor, GFile* file, GFile* other, GFileMonitorEvent event, gpointer data);
    static gboolean on_debounce(gpointer data);
    static void show_error_dialog(GtkWindow* parent, const std::string& title, const std::string& message);
};

// EWMH _NET_WORKAREA helpers: insets reserved by panels/docks for one monitor,
// and a signature string used to detect work-area changes while running.
ScreenInsets workarea_insets_for_monitor(int mon_x, int mon_y, int mon_width, int mon_height);
std::string workarea_signature();

// xfdesktop lifecycle (XFCE_DESKTOP_WINDOW root property, `xfdesktop --quit`).
bool xfdesktop_is_running();
bool xfdesktop_quit(std::string* error = nullptr);
bool xfdesktop_start(std::string* error = nullptr);

} // namespace lw::engine
