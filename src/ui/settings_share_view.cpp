// Share/Import view and Settings view.
#include "ui.h"

#include "core/paths.h"

#include <cstdio>

namespace lw::ui {

namespace {

void clear_box(GtkWidget* box) {
    if (!box) return;
    GList* ch = gtk_container_get_children(GTK_CONTAINER(box));
    for (GList* l = ch; l; l = l->next) gtk_widget_destroy(GTK_WIDGET(l->data));
    g_list_free(ch);
}

void combo_set_id_or_first(GtkWidget* combo, const std::string& id) {
    if (!gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo), id.c_str())) gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
}

} // namespace

// ----------------------------------------------------------------- Share view
GtkWidget* App::build_share_page() {
    GtkWidget* page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(page, 22);
    gtk_widget_set_margin_end(page, 22);
    gtk_widget_set_margin_top(page, 16);
    gtk_widget_set_margin_bottom(page, 14);

    gtk_box_pack_start(GTK_BOX(page), mk_label("SHARE & IMPORT", "section-title"), FALSE, FALSE, 0);
    GtkWidget* intro = mk_label(
        "Import videos (mp4, webm, mkv, mov, avi, ...), images and animated GIFs, single HTML files, web wallpaper folders "
        "with index.html, or .livewall packages. You can also drag and drop files anywhere onto this window. "
        "Export any wallpaper as a self-contained .livewall archive that you can share with other LiveWall "
        "users - no Steam account or Workshop connection required.", "hint");
    gtk_label_set_line_wrap(GTK_LABEL(intro), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(intro), 110);
    gtk_box_pack_start(GTK_BOX(page), intro, FALSE, FALSE, 0);

    GtkWidget* buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* imp_file = mk_button("Import File...", "primary-button");
    connect_simple(G_OBJECT(imp_file), "clicked", [this]() { import_dialog(false); });
    gtk_box_pack_start(GTK_BOX(buttons), imp_file, FALSE, FALSE, 0);
    GtkWidget* imp_folder = mk_button("Import Folder...", "secondary-button");
    connect_simple(G_OBJECT(imp_folder), "clicked", [this]() { import_dialog(true); });
    gtk_box_pack_start(GTK_BOX(buttons), imp_folder, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), buttons, FALSE, FALSE, 0);

    GtkWidget* sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(page), sep, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), mk_label("ALL WALLPAPERS  -  EXPORT AS .LIVEWALL", "section-title"), FALSE, FALSE, 0);
    share_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_box_pack_start(GTK_BOX(page), mk_scrolled(share_list, false), TRUE, TRUE, 0);
    return page;
}

void App::share_rebuild() {
    if (!share_list) return;
    clear_box(share_list);
    for (const Wallpaper* w : library.list()) {
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        add_class(row, "item-row");
        GtkWidget* title = mk_label(w->project.title, "setting-label");
        gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
        gtk_widget_set_hexpand(title, TRUE);
        gtk_box_pack_start(GTK_BOX(row), title, TRUE, TRUE, 0);
        GtkWidget* meta = mk_label(to_upper(w->project.type) + "  \xC2\xB7  " + (w->builtin ? "Built-in" : "Installed"), "card-meta");
        gtk_box_pack_start(GTK_BOX(row), meta, FALSE, FALSE, 0);
        GtkWidget* exp = mk_button("Export...", "secondary-button");
        add_class(exp, "small-button");
        std::string id = w->id;
        connect_simple(G_OBJECT(exp), "clicked", [this, id]() { export_wallpaper_dialog(id, window ? GTK_WIDGET(window) : nullptr); });
        gtk_box_pack_start(GTK_BOX(row), exp, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(share_list), row, FALSE, FALSE, 0);
        gtk_widget_show_all(row);
    }
}

// ----------------------------------------------------------------- Settings view
GtkWidget* App::build_settings_page() {
    GtkWidget* page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(page, 22);
    gtk_widget_set_margin_end(page, 22);
    gtk_widget_set_margin_top(page, 16);
    gtk_widget_set_margin_bottom(page, 14);
    gtk_box_pack_start(GTK_BOX(page), mk_label("SETTINGS", "section-title"), FALSE, FALSE, 0);
    GtkWidget* hint = mk_label("Performance, auto-pause and screensaver behaviour. Changes are applied immediately to the running engine.", "hint");
    gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
    gtk_box_pack_start(GTK_BOX(page), hint, FALSE, FALSE, 0);

    GtkWidget* panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    add_class(panel, "panel");
    gtk_box_pack_start(GTK_BOX(page), panel, FALSE, FALSE, 0);
    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 9);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 16);
    gtk_box_pack_start(GTK_BOX(panel), grid, FALSE, FALSE, 0);

    int row = 0;
    auto add_row = [&](const std::string& label, GtkWidget* control, const std::string& help) {
        GtkWidget* lbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_box_pack_start(GTK_BOX(lbox), mk_label(label, "setting-label"), FALSE, FALSE, 0);
        if (!help.empty()) gtk_box_pack_start(GTK_BOX(lbox), mk_label(help, "hint"), FALSE, FALSE, 0);
        gtk_widget_set_size_request(lbox, 430, -1);
        gtk_grid_attach(GTK_GRID(grid), lbox, 0, row, 1, 1);
        gtk_widget_set_halign(control, GTK_ALIGN_START);
        gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
        gtk_grid_attach(GTK_GRID(grid), control, 1, row, 1, 1);
        ++row;
    };

    set_pause_mode = gtk_combo_box_text_new();
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_pause_mode), "fullscreen", "Fullscreen apps and games");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_pause_mode), "any", "Any application window");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_pause_mode), "never", "Never pause automatically");
    add_row("Auto-pause wallpapers", set_pause_mode, "When should wallpaper animation stop to save CPU/GPU?");

    set_pause_action = gtk_combo_box_text_new();
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_pause_action), "pause", "Pause (freeze current frame)");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_pause_action), "stop", "Stop (unload renderer, show preview)");
    add_row("When auto-pausing", set_pause_action, "Pausing keeps the last frame; stopping frees the web renderer until you return.");

    set_saver_enabled = gtk_switch_new();
    add_row("Screensaver mode", set_saver_enabled, "Show the screensaver playlist fullscreen after a period of inactivity.");

    set_saver_timeout = mk_spin(300, 5, 86400, 5, 0);
    add_row("Screensaver idle timeout (seconds)", set_saver_timeout, "Minimum 5 seconds. Any mouse or keyboard input exits the screensaver.");

    set_saver_playlist = gtk_combo_box_text_new();
    add_row("Screensaver playlist", set_saver_playlist, "Playlist cycled while the screensaver is active.");

    set_hw = gtk_switch_new();
    add_row("Hardware acceleration", set_hw, "Use GPU-accelerated WebKit rendering. Recreates wallpaper windows when changed.");

    set_mute = gtk_switch_new();
    add_row("Mute video wallpapers", set_mute, "Video wallpapers play muted by default. Unmute only if the video has useful audio.");

    set_fps = gtk_combo_box_text_new();
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_fps), "15", "15 FPS  (lowest power)");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_fps), "30", "30 FPS  (balanced)");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_fps), "60", "60 FPS  (smoothest)");
    add_row("Max animation frame rate", set_fps, "Frame limiter for scenes and web wallpapers.");

    set_autostart = gtk_switch_new();
    add_row("Start engine with desktop session", set_autostart, "Writes ~/.config/autostart/livewall.desktop so wallpapers start at login.");

    set_desktop_icons = gtk_switch_new();
    add_row("Show desktop icons", set_desktop_icons,
            "Replaces xfdesktop while running; draws Desktop files, Home and Trash.");

    GtkWidget* actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* save = mk_button("Save Settings", "primary-button");
    connect_simple(G_OBJECT(save), "clicked", [this]() { settings_save(); });
    gtk_box_pack_start(GTK_BOX(actions), save, FALSE, FALSE, 0);
    gtk_widget_set_margin_top(actions, 10);
    gtk_box_pack_start(GTK_BOX(page), actions, FALSE, FALSE, 0);

    GtkWidget* note = mk_label(
        "Desktop icons are drawn by LiveWall itself: single-click selects, double-click opens, right-click shows actions, "
        "F2 renames and Delete moves to Trash. Files can be dropped onto the desktop from a file manager. "
        "When LiveWall stops, xfdesktop is restored automatically.", "hint");
    gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(note), 100);
    gtk_widget_set_margin_top(note, 6);
    gtk_box_pack_start(GTK_BOX(page), note, FALSE, FALSE, 0);
    return page;
}

void App::settings_load_controls() {
    if (!set_pause_mode) return;
    Settings s = state_settings(*this);
    combo_set_id_or_first(set_pause_mode, s.pause_mode);
    combo_set_id_or_first(set_pause_action, s.pause_action);
    gtk_switch_set_active(GTK_SWITCH(set_saver_enabled), s.screensaver_enabled);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(set_saver_timeout), s.screensaver_timeout);
    gtk_switch_set_active(GTK_SWITCH(set_hw), s.hardware_acceleration);
    gtk_switch_set_active(GTK_SWITCH(set_mute), s.mute_video);
    combo_set_id_or_first(set_fps, std::to_string(s.fps_limit));
    gtk_switch_set_active(GTK_SWITCH(set_autostart), s.autostart || fs::is_regular_file(paths::autostart_file()));
    gtk_switch_set_active(GTK_SWITCH(set_desktop_icons), s.desktop_icons);

    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(set_saver_playlist));
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_saver_playlist), "__all__", "All installed wallpapers (shuffled)");
    for (const auto& p : playlists_from_state()) {
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(set_saver_playlist), p.id.c_str(), p.name.c_str());
    }
    combo_set_id_or_first(set_saver_playlist, s.screensaver_playlist.empty() ? "__all__" : s.screensaver_playlist);
}

void App::settings_save() {
    if (!set_pause_mode) return;
    Settings s = state_settings(*this);
    const gchar* v = gtk_combo_box_get_active_id(GTK_COMBO_BOX(set_pause_mode));
    if (v) s.pause_mode = v;
    v = gtk_combo_box_get_active_id(GTK_COMBO_BOX(set_pause_action));
    if (v) s.pause_action = v;
    s.screensaver_enabled = gtk_switch_get_active(GTK_SWITCH(set_saver_enabled)) ? true : false;
    s.screensaver_timeout = static_cast<int>(gtk_spin_button_get_value(GTK_SPIN_BUTTON(set_saver_timeout)));
    v = gtk_combo_box_get_active_id(GTK_COMBO_BOX(set_saver_playlist));
    s.screensaver_playlist = (v && std::string(v) != "__all__") ? std::string(v) : "";
    s.hardware_acceleration = gtk_switch_get_active(GTK_SWITCH(set_hw)) ? true : false;
    s.mute_video = gtk_switch_get_active(GTK_SWITCH(set_mute)) ? true : false;
    v = gtk_combo_box_get_active_id(GTK_COMBO_BOX(set_fps));
    if (v) s.fps_limit = std::atoi(v);
    s.autostart = gtk_switch_get_active(GTK_SWITCH(set_autostart)) ? true : false;
    s.desktop_icons = gtk_switch_get_active(GTK_SWITCH(set_desktop_icons)) ? true : false;
    JDoc sd = settings_to_json(s);
    std::string req = "{\"cmd\":\"update_settings\",\"settings\":" + sd.dump(false) + "}";
    JDoc out;
    std::string err;
    if (!ui_ipc(req, &out, &err)) {
        set_status("Saving settings failed: " + err, -1);
        return;
    }
    bool autostart_ok = write_autostart(s.autostart);
    refresh_state(false);
    settings_load_controls();
    if (!autostart_ok) set_status("Settings saved, but autostart file could not be written", -1);
    else set_status("Settings saved", 1);
}

} // namespace lw::ui
