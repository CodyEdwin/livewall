// Playlists view: list of playlists, item editing, rotation settings and playback.
#include "ui.h"

#include <algorithm>
#include <cstdio>

namespace lw::ui {

namespace {

void clear_box(GtkWidget* box) {
    if (!box) return;
    GList* ch = gtk_container_get_children(GTK_CONTAINER(box));
    for (GList* l = ch; l; l = l->next) gtk_widget_destroy(GTK_WIDGET(l->data));
    g_list_free(ch);
}

void on_playlist_row_selected(GtkListBox* box, GtkListBoxRow* row, gpointer data) {
    (void)box;
    auto* app = static_cast<App*>(data);
    if (app->updating_controls || !row) return;
    const char* id = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "pl-id"));
    if (!id) return;
    if (app->selected_playlist != id || app->editing_new) app->playlists_select_row(id, false);
}

void on_playlist_row_activated(GtkListBox* box, GtkListBoxRow* row, gpointer data) {
    on_playlist_row_selected(box, row, data);
}

} // namespace

std::vector<Playlist> App::playlists_from_state() const {
    std::vector<Playlist> out;
    if (!state_doc.is_object()) return out;
    JsonNode* n = json_object_get_member(state_doc.obj(), "playlists");
    if (!n || !JSON_NODE_HOLDS_ARRAY(n)) return out;
    JsonArray* arr = json_node_get_array(n);
    for (guint i = 0; i < json_array_get_length(arr); ++i) {
        JsonNode* item = json_array_get_element(arr, i);
        if (!item || !JSON_NODE_HOLDS_OBJECT(item)) continue;
        try {
            out.push_back(validate_playlist(json_node_get_object(item)));
        } catch (const std::exception&) {
        }
    }
    return out;
}

GtkWidget* App::build_playlists_page() {
    GtkWidget* page = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);

    // ---- left: playlist list
    GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    add_class(left, "side-panel");
    gtk_widget_set_size_request(left, 270, -1);
    gtk_box_pack_start(GTK_BOX(page), left, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left), mk_label("PLAYLISTS", "section-title"), FALSE, FALSE, 0);
    GtkWidget* new_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget* new_btn = mk_button("New Playlist", "primary-button");
    add_class(new_btn, "small-button");
    connect_simple(G_OBJECT(new_btn), "clicked", [this]() { playlists_new(); });
    gtk_box_pack_start(GTK_BOX(new_row), new_btn, TRUE, TRUE, 0);
    GtkWidget* del_btn = mk_button("Delete", "danger-button");
    add_class(del_btn, "small-button");
    connect_simple(G_OBJECT(del_btn), "clicked", [this]() { playlists_delete(); });
    gtk_box_pack_start(GTK_BOX(new_row), del_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left), new_row, FALSE, FALSE, 0);
    GtkWidget* hint = mk_label("Playlists rotate wallpapers on a monitor, either automatically or with the next / previous buttons.", "hint");
    gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(hint), 34);
    gtk_box_pack_start(GTK_BOX(left), hint, FALSE, FALSE, 0);
    playlist_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(playlist_list), GTK_SELECTION_SINGLE);
    g_signal_connect(playlist_list, "row-selected", G_CALLBACK(on_playlist_row_selected), this);
    g_signal_connect(playlist_list, "row-activated", G_CALLBACK(on_playlist_row_activated), this);
    gtk_box_pack_start(GTK_BOX(left), mk_scrolled(playlist_list, false), TRUE, TRUE, 0);

    // ---- right: form
    GtkWidget* right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 9);
    gtk_widget_set_hexpand(right, TRUE);
    gtk_widget_set_margin_start(right, 18);
    gtk_widget_set_margin_end(right, 18);
    gtk_widget_set_margin_top(right, 16);
    gtk_widget_set_margin_bottom(right, 14);
    gtk_box_pack_start(GTK_BOX(page), right, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(right), mk_label("EDIT PLAYLIST", "section-title"), FALSE, FALSE, 0);

    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 7);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
    GtkWidget* name_lbl = mk_label("Name", "setting-label");
    pl_name_entry = gtk_entry_new();
    gtk_widget_set_hexpand(pl_name_entry, TRUE);
    gtk_grid_attach(GTK_GRID(grid), name_lbl, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), pl_name_entry, 1, 0, 1, 1);
    GtkWidget* int_lbl = mk_label("Rotate every (seconds)", "setting-label");
    pl_interval_spin = mk_spin(30, 1, 86400, 1, 0);
    gtk_widget_set_halign(pl_interval_spin, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), int_lbl, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), pl_interval_spin, 1, 1, 1, 1);
    GtkWidget* shuf_lbl = mk_label("Shuffle (never repeat the same wallpaper twice in a row)", "setting-label");
    pl_shuffle_switch = gtk_switch_new();
    gtk_widget_set_halign(pl_shuffle_switch, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), shuf_lbl, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), pl_shuffle_switch, 1, 2, 1, 1);
    gtk_box_pack_start(GTK_BOX(right), grid, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(right), mk_label("WALLPAPERS IN THIS PLAYLIST", "section-title"), FALSE, FALSE, 0);
    pl_items_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget* items_scroll = mk_scrolled(pl_items_box, false);
    gtk_widget_set_vexpand(items_scroll, TRUE);
    gtk_box_pack_start(GTK_BOX(right), items_scroll, TRUE, TRUE, 0);

    GtkWidget* add_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    pl_add_combo = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(pl_add_combo, TRUE);
    gtk_box_pack_start(GTK_BOX(add_row), pl_add_combo, TRUE, TRUE, 0);
    GtkWidget* add_btn = mk_button("Add Wallpaper", "secondary-button");
    connect_simple(G_OBJECT(add_btn), "clicked", [this]() { playlists_add_item(); });
    gtk_box_pack_start(GTK_BOX(add_row), add_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right), add_row, FALSE, FALSE, 0);

    GtkWidget* sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(right), sep, FALSE, FALSE, 0);
    GtkWidget* action_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* mon_lbl = mk_label("Monitor", "setting-label");
    gtk_box_pack_start(GTK_BOX(action_row), mon_lbl, FALSE, FALSE, 0);
    pl_monitor_combo = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(pl_monitor_combo, TRUE);
    gtk_box_pack_start(GTK_BOX(action_row), pl_monitor_combo, TRUE, TRUE, 0);
    GtkWidget* save_btn = mk_button("Save Playlist", "primary-button");
    connect_simple(G_OBJECT(save_btn), "clicked", [this]() { playlists_save(false, false); });
    gtk_box_pack_start(GTK_BOX(action_row), save_btn, FALSE, FALSE, 0);
    pl_play_button = mk_button("Play on Monitor", "secondary-button");
    connect_simple(G_OBJECT(pl_play_button), "clicked", [this]() { playlists_save(true, true); });
    gtk_box_pack_start(GTK_BOX(action_row), pl_play_button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right), action_row, FALSE, FALSE, 0);

    gtk_widget_show_all(page);
    library_fill_monitor_combo(pl_monitor_combo, true);
    return page;
}

void App::playlists_reload() {
    auto pls = playlists_from_state();
    if (!selected_playlist.empty() || !pls.empty()) {
        const std::string want = selected_playlist.empty() ? pls.front().id : selected_playlist;
        updating_controls = true;
        playlists_rebuild_list();
        updating_controls = false;
        bool found = false;
        for (const auto& p : pls)
            if (p.id == want) found = true;
        if (found) {
            playlists_select_row(want, false);
            return;
        }
    }
    updating_controls = true;
    playlists_rebuild_list();
    editing_playlist = Playlist{};
    selected_playlist.clear();
    updating_controls = false;
    playlists_render_form();
}

void App::playlists_rebuild_list() {
    clear_box(playlist_list);
    auto pls = playlists_from_state();
    GtkListBoxRow* to_select = nullptr;
    for (const auto& p : pls) {
        GtkWidget* row = gtk_list_box_row_new();
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
        add_class(box, "playlist-row");
        GtkWidget* name = mk_label(p.name, "playlist-name");
        gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
        char info[128];
        std::snprintf(info, sizeof(info), "%zu wallpaper%s  \xC2\xB7  %ds%s", p.items.size(), p.items.size() == 1 ? "" : "s",
                      static_cast<int>(p.interval), p.shuffle ? "  \xC2\xB7  shuffle" : "");
        GtkWidget* meta = mk_label(info, "card-meta");
        gtk_box_pack_start(GTK_BOX(box), name, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), meta, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(row), box);
        g_object_set_data_full(G_OBJECT(row), "pl-id", g_strdup(p.id.c_str()), g_free);
        gtk_container_add(GTK_CONTAINER(playlist_list), row);
        gtk_widget_show_all(row);
        if (p.id == selected_playlist) to_select = GTK_LIST_BOX_ROW(row);
    }
    if (to_select) gtk_list_box_select_row(GTK_LIST_BOX(playlist_list), to_select);
}

void App::playlists_select_row(const std::string& id, bool is_new) {
    if (!is_new) {
        auto pls = playlists_from_state();
        bool found = false;
        for (const auto& p : pls) {
            if (p.id == id) {
                editing_playlist = p;
                found = true;
                break;
            }
        }
        if (!found) return;
        editing_new = false;
    } else {
        editing_new = true;
    }
    selected_playlist = id;
    updating_controls = true;
    int index = 0, hit = -1;
    GList* children = gtk_container_get_children(GTK_CONTAINER(playlist_list));
    for (GList* l = children; l; l = l->next, ++index) {
        GtkWidget* row = GTK_WIDGET(l->data);
        const char* rid = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "pl-id"));
        if (rid && id == rid) hit = index;
    }
    g_list_free(children);
    if (hit >= 0) {
        GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(playlist_list), hit);
        if (row) gtk_list_box_select_row(GTK_LIST_BOX(playlist_list), row);
    } else {
        gtk_list_box_unselect_all(GTK_LIST_BOX(playlist_list));
    }
    updating_controls = false;
    playlists_render_form();
}

void App::playlists_render_form() {
    updating_controls = true;
    const bool has = !editing_playlist.id.empty();
    gtk_entry_set_text(GTK_ENTRY(pl_name_entry), has ? editing_playlist.name.c_str() : "");
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(pl_interval_spin), has ? editing_playlist.interval : 30.0);
    gtk_switch_set_active(GTK_SWITCH(pl_shuffle_switch), has ? editing_playlist.shuffle : false);
    gtk_widget_set_sensitive(pl_name_entry, has);
    gtk_widget_set_sensitive(pl_interval_spin, has);
    gtk_widget_set_sensitive(pl_shuffle_switch, has);
    gtk_widget_set_sensitive(pl_play_button, has && !editing_new);
    library_fill_monitor_combo(pl_monitor_combo, true);
    updating_controls = false;
    playlists_render_items();
}

void App::playlists_render_items() {
    clear_box(pl_items_box);
    for (std::size_t i = 0; i < editing_playlist.items.size(); ++i) {
        const std::string& wid = editing_playlist.items[i];
        const Wallpaper* w = library.get(wid);
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        add_class(row, "item-row");
        char idx[32];
        std::snprintf(idx, sizeof(idx), "%zu.", i + 1);
        gtk_box_pack_start(GTK_BOX(row), mk_label(idx, "hint"), FALSE, FALSE, 0);
        GtkWidget* title = mk_label(w ? (w->project.title + "  (" + wid + ")") : (wid + "  (missing)"), "setting-label");
        gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
        gtk_widget_set_hexpand(title, TRUE);
        gtk_widget_set_tooltip_text(title, w ? w->project.description.c_str() : "This wallpaper is not installed");
        gtk_box_pack_start(GTK_BOX(row), title, TRUE, TRUE, 0);
        GtkWidget* up = mk_button("Up", "ghost-button");
        add_class(up, "small-button");
        gtk_widget_set_sensitive(up, i > 0);
        connect_simple(G_OBJECT(up), "clicked", [this, i]() { playlists_move_item(static_cast<int>(i), -1); });
        gtk_box_pack_start(GTK_BOX(row), up, FALSE, FALSE, 0);
        GtkWidget* down = mk_button("Down", "ghost-button");
        add_class(down, "small-button");
        gtk_widget_set_sensitive(down, i + 1 < editing_playlist.items.size());
        connect_simple(G_OBJECT(down), "clicked", [this, i]() { playlists_move_item(static_cast<int>(i), 1); });
        gtk_box_pack_start(GTK_BOX(row), down, FALSE, FALSE, 0);
        GtkWidget* rem = mk_button("Remove", "danger-button");
        add_class(rem, "small-button");
        connect_simple(G_OBJECT(rem), "clicked", [this, i]() { playlists_remove_item(static_cast<int>(i)); });
        gtk_box_pack_start(GTK_BOX(row), rem, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(pl_items_box), row, FALSE, FALSE, 0);
        gtk_widget_show_all(row);
    }
    // Populate the "add wallpaper" combo with wallpapers not yet in the playlist.
    updating_controls = true;
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(pl_add_combo));
    pl_available_ids.clear();
    for (const Wallpaper* w : library.available()) {
        if (!editing_playlist.id.empty()) {
            if (std::find(editing_playlist.items.begin(), editing_playlist.items.end(), w->id) != editing_playlist.items.end()) continue;
        }
        std::string label = w->project.title + "  (" + w->project.type + ")";
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(pl_add_combo), w->id.c_str(), label.c_str());
        pl_available_ids.push_back(w->id);
    }
    if (!pl_available_ids.empty()) gtk_combo_box_set_active(GTK_COMBO_BOX(pl_add_combo), 0);
    gtk_widget_set_sensitive(pl_add_combo, !editing_playlist.id.empty() && !pl_available_ids.empty());
    updating_controls = false;
}

void App::playlists_new() {
    auto pls = playlists_from_state();
    int n = 1;
    std::string id;
    while (true) {
        id = "playlist-" + std::to_string(n);
        bool taken = false;
        for (const auto& p : pls)
            if (p.id == id) taken = true;
        if (!taken) break;
        ++n;
    }
    editing_playlist = Playlist{id, "New Playlist", {}, 30.0, false};
    editing_new = true;
    selected_playlist = id;
    gtk_list_box_unselect_all(GTK_LIST_BOX(playlist_list));
    playlists_render_form();
    set_status("New playlist started - edit it and press Save Playlist", 0);
}

void App::playlists_delete() {
    if (selected_playlist.empty() || editing_new) {
        editing_playlist = Playlist{};
        editing_new = false;
        selected_playlist.clear();
        playlists_reload();
        return;
    }
    std::string id = selected_playlist;
    JDoc out;
    std::string err;
    if (!ui_ipc("{\"cmd\":\"playlist_delete\",\"id\":" + json_string_escape(id) + "}", &out, &err)) {
        set_status("Delete playlist failed: " + err, -1);
        return;
    }
    selected_playlist.clear();
    refresh_state(false);
    playlists_reload();
    set_status("Playlist deleted", 1);
}

void App::playlists_save(bool quiet, bool then_play) {
    if (editing_playlist.id.empty()) return;
    editing_playlist.name = gtk_entry_get_text(GTK_ENTRY(pl_name_entry));
    editing_playlist.interval = gtk_spin_button_get_value(GTK_SPIN_BUTTON(pl_interval_spin));
    editing_playlist.shuffle = gtk_switch_get_active(GTK_SWITCH(pl_shuffle_switch)) ? true : false;
    if (editing_playlist.name.empty()) {
        if (!quiet) set_status("Playlist name must not be empty", -1);
        return;
    }
    JDoc pl = playlist_to_json(editing_playlist);
    std::string req = "{\"cmd\":\"playlist_upsert\",\"playlist\":" + pl.dump(false) + "}";
    JDoc out;
    std::string err;
    if (!ui_ipc(req, &out, &err)) {
        if (!quiet) set_status("Save playlist failed: " + err, -1);
        return;
    }
    const bool was_new = editing_new;
    editing_new = false;
    refresh_state(false);
    playlists_reload();
    if (!quiet || then_play) set_status(std::string(was_new ? "Created playlist " : "Saved playlist ") + editing_playlist.name, 1);
    if (then_play) {
        std::string mon = combo_active_id(pl_monitor_combo);
        std::string preq = "{\"cmd\":\"play_playlist\",\"id\":" + json_string_escape(editing_playlist.id) +
                           ",\"monitor\":" + json_string_escape(mon) + "}";
        JDoc pout;
        std::string perr;
        if (!ui_ipc(preq, &pout, &perr)) {
            set_status("Play playlist failed: " + perr, -1);
            return;
        }
        set_status("Playing playlist " + editing_playlist.name + " on " + (mon == "all" ? "all monitors" : mon), 1);
        refresh_state(true);
    }
}

void App::playlists_add_item() {
    if (editing_playlist.id.empty()) return;
    int idx = gtk_combo_box_get_active(GTK_COMBO_BOX(pl_add_combo));
    if (idx < 0 || static_cast<std::size_t>(idx) >= pl_available_ids.size()) return;
    const std::string& id = pl_available_ids[static_cast<std::size_t>(idx)];
    if (std::find(editing_playlist.items.begin(), editing_playlist.items.end(), id) == editing_playlist.items.end())
        editing_playlist.items.push_back(id);
    playlists_render_items();
    set_status("Added to playlist - press Save Playlist to apply", 0);
}

void App::playlists_remove_item(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= editing_playlist.items.size()) return;
    editing_playlist.items.erase(editing_playlist.items.begin() + index);
    playlists_render_items();
    set_status("Removed from playlist - press Save Playlist to apply", 0);
}

void App::playlists_move_item(int index, int dir) {
    int other = index + dir;
    if (index < 0 || other < 0 || static_cast<std::size_t>(other) >= editing_playlist.items.size()) return;
    std::swap(editing_playlist.items[static_cast<std::size_t>(index)], editing_playlist.items[static_cast<std::size_t>(other)]);
    playlists_render_items();
    set_status("Reordered - press Save Playlist to apply", 0);
}

} // namespace lw::ui
