// Internal declarations shared by the LiveWall GTK3 UI modules.
#pragma once

#include "core/json_util.h"
#include "core/library.h"
#include "core/models.h"
#include "core/state.h"
#include "engine/view.h"

#include <gtk/gtk.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace lw::ui {

struct MonitorInfo {
    std::string id;
    std::string name;
    int width = 0;
    int height = 0;
};

struct App {
    App();
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    GtkWidget* window = nullptr;
    GtkWidget* stack = nullptr;
    std::vector<std::pair<std::string, GtkWidget*>> nav_buttons;
    GtkWidget* now_playing_label = nullptr;
    GtkWidget* status_label = nullptr;
    GtkWidget* pause_button = nullptr;
    std::string current_tab = "library";
    guint poll_source = 0;

    JDoc state_doc;
    bool have_state = false;
    bool preview_hw = true;
    bool updating_controls = false;

    Library library;

    // ---- library view
    GtkWidget* search_entry = nullptr;
    GtkWidget* filter_bar = nullptr;
    GtkWidget* flowbox = nullptr;
    std::vector<std::string> card_ids;
    std::string active_filter = "all";
    std::string selected_id;
    GtkWidget* detail_title = nullptr;
    GtkWidget* detail_meta = nullptr;
    GtkWidget* detail_desc = nullptr;
    GtkWidget* detail_tags = nullptr;
    GtkWidget* detail_settings_box = nullptr;
    GtkWidget* detail_settings_scroll = nullptr;
    GtkWidget* detail_buttons = nullptr;
    GtkWidget* monitor_combo = nullptr;
    GtkWidget* apply_button = nullptr;
    GtkWidget* edit_button = nullptr;
    GtkWidget* export_button = nullptr;
    GtkWidget* delete_button = nullptr;
    GtkWidget* preview_aspect = nullptr;
    GtkWidget* preview_holder = nullptr;
    std::unique_ptr<engine::WallpaperView> preview;
    std::map<std::string, std::map<std::string, SettingValue>> local_settings;

    // ---- playlists view
    std::string selected_playlist;
    Playlist editing_playlist;
    bool editing_new = false;
    GtkWidget* playlist_list = nullptr;
    GtkWidget* pl_name_entry = nullptr;
    GtkWidget* pl_interval_spin = nullptr;
    GtkWidget* pl_shuffle_switch = nullptr;
    GtkWidget* pl_items_box = nullptr;
    GtkWidget* pl_add_combo = nullptr;
    GtkWidget* pl_monitor_combo = nullptr;
    GtkWidget* pl_play_button = nullptr;
    GtkWidget* pl_delete_button = nullptr;
    std::vector<std::string> pl_available_ids;

    // ---- share view
    GtkWidget* share_list = nullptr;

    // ---- settings view
    GtkWidget* set_pause_mode = nullptr;
    GtkWidget* set_pause_action = nullptr;
    GtkWidget* set_saver_enabled = nullptr;
    GtkWidget* set_saver_timeout = nullptr;
    GtkWidget* set_saver_playlist = nullptr;
    GtkWidget* set_hw = nullptr;
    GtkWidget* set_mute = nullptr;
    GtkWidget* set_fps = nullptr;
    GtkWidget* set_autostart = nullptr;
    GtkWidget* set_desktop_icons = nullptr;

    // ---- editor view
    bool editor_initialized = false;
    JDoc editor_scene;
    JDoc editor_settings;
    std::string editor_title = "My Scene";
    std::string editor_author = "You";
    std::string editor_desc;
    fs::path editor_asset_dir;
    std::map<std::string, fs::path> editor_assets; // scene src -> source file to copy on save
    int editor_selected = -1;
    GtkWidget* ed_title_entry = nullptr;
    GtkWidget* ed_author_entry = nullptr;
    GtkWidget* ed_desc_entry = nullptr;
    GtkWidget* ed_layers_box = nullptr;
    GtkWidget* ed_props_box = nullptr;
    GtkWidget* ed_preview_aspect = nullptr;
    GtkWidget* ed_preview_holder = nullptr;
    GtkWidget* ed_status_label = nullptr;
    GtkWidget* ed_save_button = nullptr;
    std::unique_ptr<engine::WallpaperView> ed_preview;
    bool ed_updating = false;
    guint ed_refresh_source = 0;

    // ---- app.cpp
    void build_window();
    void switch_tab(const std::string& tab);
    void set_status(const std::string& msg, int kind = 0); // 0 idle, 1 ok, -1 error
    void update_header();
    void refresh_state(bool update_views = false);
    void on_poll();
    void on_drop_uris(const std::vector<std::string>& uris);
    void toggle_pause();

    // ---- library_view.cpp
    GtkWidget* build_library_page();
    void library_rebuild_filters();
    void library_rebuild_cards();
    void library_select(const std::string& id, bool force = false);
    void library_update_detail();
    void library_build_settings();
    std::map<std::string, SettingValue> current_settings_for(const std::string& wid);
    void library_reload_preview();
    void library_apply();
    std::vector<MonitorInfo> monitors_from_state() const;
    void library_fill_monitor_combo(GtkWidget* combo, bool include_all);
    std::string combo_active_id(GtkWidget* combo) const;
    void library_send_setting(const std::string& key, const SettingValue& value);
    void export_wallpaper_dialog(const std::string& id, GtkWidget* parent);
    void export_wallpaper_to(const std::string& id, std::string dest, bool show_status = true);
    void import_dialog(bool folder);
    void library_delete_selected();
    void library_edit_selected();
    std::string primary_monitor_id() const;

    // ---- playlists_view.cpp
    GtkWidget* build_playlists_page();
    void playlists_reload();
    void playlists_rebuild_list();
    void playlists_select_row(const std::string& id, bool is_new = false);
    void playlists_render_form();
    void playlists_render_items();
    void playlists_save(bool quiet, bool then_play);
    void playlists_new();
    void playlists_delete();
    void playlists_add_item();
    void playlists_remove_item(int index);
    void playlists_move_item(int index, int dir);
    std::vector<Playlist> playlists_from_state() const;

    // ---- settings_share_view.cpp
    GtkWidget* build_share_page();
    GtkWidget* build_settings_page();
    void share_rebuild();
    void settings_load_controls();
    void settings_save();

    // ---- editor_view.cpp
    GtkWidget* build_editor_page();
    void editor_ensure_initialized();
    void editor_new_scene();
    void editor_load_scene_copy(const std::string& wallpaper_id);
    void editor_rebuild_layers();
    void editor_select_layer(int index);
    void editor_build_props();
    void editor_schedule_preview();
    void editor_refresh_preview_now();
    void editor_add_layer(const std::string& type);
    void editor_delete_layer();
    void editor_move_layer(int dir);
    void editor_duplicate_layer();
    void editor_choose_image(int layer_index);
    void editor_save();
    JsonArray* editor_layers() const;
    JsonObject* editor_selected_layer() const;
    int editor_layer_count() const;
    std::string editor_next_layer_id(const std::string& type) const;
    void editor_set_layer_field(const std::string& key, JsonNode* value_owned); // takes ownership
};

// ---- widgets.cpp helpers
GtkWidget* mk_label(const std::string& text, const char* css_class = nullptr);
GtkWidget* mk_button(const std::string& text, const char* css_class = nullptr);
GtkWidget* mk_scrolled(GtkWidget* child, bool horizontal = false);
GtkWidget* mk_spin(double value, double min, double max, double step, int digits = 0);
void add_class(GtkWidget* w, const char* cls);
void remove_class(GtkWidget* w, const char* cls);
void set_class(GtkWidget* w, const char* cls, bool enabled);
bool ui_ipc(const std::string& request, JDoc* out_doc, std::string* err);
std::map<std::string, SettingValue> state_wallpaper_settings(const App& app, const std::string& wid);
Settings state_settings(const App& app);
std::map<std::string, SettingDef> state_setting_defs(const App& app, const std::string& wid);
bool hex_to_rgba(const std::string& hex, GdkRGBA& out);
std::string rgba_to_hex(const GdkRGBA& c, bool with_alpha = false);
std::string exe_path();
bool write_autostart(bool enabled);
std::string choose_file(GtkWindow* parent, bool save, const std::string& title, const std::string& suggested = "");
std::string choose_folder(GtkWindow* parent, const std::string& title);
GtkWidget* make_color_button(const std::string& hex, bool alpha = false);
void color_button_set(GtkWidget* button, const std::string& hex);
std::string color_button_get(GtkWidget* button, bool alpha = false);
std::string setting_value_to_string(const SettingValue& v);
SettingValue parse_setting_value(const std::string& raw);
std::string base_name(const std::string& path);
void apply_tooltip(GtkWidget* w, const char* tip);
void connect_simple(GObject* obj, const char* signal, std::function<void()> fn);
void connect_switch(GtkWidget* sw, std::function<void(bool)> fn);

} // namespace lw::ui
