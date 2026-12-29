// Installed wallpapers browser: filters, card grid, live preview, settings, apply.
#include "ui.h"

#include "core/playlists.h"

#include <algorithm>
#include <cstdio>

namespace lw::ui {

namespace {

void clear_container(GtkWidget* container) {
    if (!container) return;
    GList* ch = gtk_container_get_children(GTK_CONTAINER(container));
    for (GList* l = ch; l; l = l->next) gtk_widget_destroy(GTK_WIDGET(l->data));
    g_list_free(ch);
}

std::string fmt_double(double v) {
    char buf[64];
    if (v == static_cast<double>(static_cast<long long>(v))) std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(v));
    else std::snprintf(buf, sizeof(buf), "%.6g", v);
    return buf;
}

GdkPixbuf* load_card_thumb(const Wallpaper& w, int tw, int th) {
    auto tp = w.thumbnail_path();
    if (tp) {
        GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(tp->c_str(), tw, th, FALSE, nullptr);
        if (pb) return pb;
    }
    GdkPixbuf* pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, tw, th);
    gdk_pixbuf_fill(pb, 0x1a2440ff);
    return pb;
}

void on_card_activated(GtkFlowBox* box, GtkFlowBoxChild* child, gpointer data) {
    (void)box;
    auto* app = static_cast<App*>(data);
    GtkWidget* card = gtk_bin_get_child(GTK_BIN(child));
    const char* id = card ? static_cast<const char*>(g_object_get_data(G_OBJECT(card), "wp-id")) : nullptr;
    if (id) app->library_select(id);
}

void on_filter_clicked(GtkButton* btn, gpointer data) {
    auto* app = static_cast<App*>(data);
    const char* filter = static_cast<const char*>(g_object_get_data(G_OBJECT(btn), "wp-filter"));
    if (!filter) return;
    app->active_filter = filter;
    app->library_rebuild_filters();
    app->library_rebuild_cards();
}

// Mouse wheel over a setting slider scrolls the settings panel instead of
// accidentally changing the slider value.
gboolean on_settings_scale_scroll(GtkWidget* widget, GdkEventScroll* event, gpointer data) {
    (void)data;
    GtkWidget* sw = gtk_widget_get_ancestor(widget, GTK_TYPE_SCROLLED_WINDOW);
    if (!sw || !event) return FALSE;
    GtkAdjustment* adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sw));
    if (!adj) return FALSE;
    double delta = 0.0;
    if (event->direction == GDK_SCROLL_UP) delta = -48.0;
    else if (event->direction == GDK_SCROLL_DOWN) delta = 48.0;
    else if (event->direction == GDK_SCROLL_SMOOTH) delta = event->delta_y * 48.0;
    else return FALSE;
    double lower = gtk_adjustment_get_lower(adj);
    double upper = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
    if (upper < lower) upper = lower;
    double value = std::max(lower, std::min(upper, gtk_adjustment_get_value(adj) + delta));
    gtk_adjustment_set_value(adj, value);
    return TRUE;
}

} // namespace

GtkWidget* App::build_library_page() {
    GtkWidget* page = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);

    // ---- left column: search + filters + card grid
    GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    add_class(left, "main-area");
    gtk_widget_set_hexpand(left, TRUE);
    gtk_box_pack_start(GTK_BOX(page), left, TRUE, TRUE, 0);

    GtkWidget* controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(controls, 14);
    gtk_widget_set_margin_end(controls, 10);
    gtk_widget_set_margin_top(controls, 12);
    search_entry = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(search_entry), "Search wallpapers by title, tag or author...");
    gtk_widget_set_size_request(search_entry, 300, -1);
    gtk_widget_set_hexpand(search_entry, TRUE);
    add_class(search_entry, "search-entry");
    connect_simple(G_OBJECT(search_entry), "changed", [this]() { library_rebuild_cards(); });
    gtk_box_pack_start(GTK_BOX(controls), search_entry, TRUE, TRUE, 0);

    filter_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_pack_end(GTK_BOX(controls), filter_bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left), controls, FALSE, FALSE, 0);

    flowbox = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flowbox), GTK_SELECTION_SINGLE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flowbox), TRUE);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flowbox), 2);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flowbox), 4);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flowbox), 10);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flowbox), 10);
    gtk_flow_box_set_activate_on_single_click(GTK_FLOW_BOX(flowbox), TRUE);
    gtk_widget_set_valign(flowbox, GTK_ALIGN_START);
    gtk_widget_set_halign(flowbox, GTK_ALIGN_START);
    gtk_widget_set_margin_start(flowbox, 12);
    gtk_widget_set_margin_end(flowbox, 10);
    gtk_widget_set_margin_top(flowbox, 2);
    gtk_widget_set_margin_bottom(flowbox, 14);
    g_signal_connect(flowbox, "child-activated", G_CALLBACK(on_card_activated), this);
    GtkWidget* grid_scroll = mk_scrolled(flowbox, false);
    gtk_box_pack_start(GTK_BOX(left), grid_scroll, TRUE, TRUE, 0);

    // ---- right column: detail panel
    GtkWidget* detail = gtk_box_new(GTK_ORIENTATION_VERTICAL, 9);
    add_class(detail, "detail-panel");
    gtk_widget_set_size_request(detail, 372, -1);
    gtk_widget_set_vexpand(detail, TRUE);
    gtk_box_pack_start(GTK_BOX(page), detail, FALSE, TRUE, 0);

    preview_aspect = gtk_aspect_frame_new(nullptr, 0.5f, 0.5f, 16.0f / 9.0f, FALSE);
    gtk_widget_set_hexpand(preview_aspect, TRUE);
    gtk_widget_set_valign(preview_aspect, GTK_ALIGN_START);
    gtk_widget_set_size_request(preview_aspect, 334, 190);
    add_class(preview_aspect, "preview-frame");
    preview = std::make_unique<engine::WallpaperView>(false, preview_hw, true);
    gtk_container_add(GTK_CONTAINER(preview_aspect), preview->widget());
    gtk_box_pack_start(GTK_BOX(detail), preview_aspect, FALSE, FALSE, 0);

    // Description, tags and per-wallpaper settings scroll together so wallpapers
    // with many controls (e.g. Nebula Shader) stay reachable in a compact window.
    GtkWidget* info_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 9);
    gtk_widget_set_hexpand(info_box, TRUE);
    gtk_widget_set_valign(info_box, GTK_ALIGN_START);
    detail_title = mk_label("Select a wallpaper", "detail-title");
    gtk_label_set_ellipsize(GTK_LABEL(detail_title), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(info_box), detail_title, FALSE, FALSE, 0);
    detail_meta = mk_label("", "meta-pill");
    gtk_label_set_xalign(GTK_LABEL(detail_meta), 0.0f);
    gtk_box_pack_start(GTK_BOX(info_box), detail_meta, FALSE, FALSE, 0);
    detail_desc = mk_label("", "detail-desc");
    gtk_label_set_line_wrap(GTK_LABEL(detail_desc), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(detail_desc), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(detail_desc), 46);
    gtk_label_set_lines(GTK_LABEL(detail_desc), 4);
    gtk_label_set_ellipsize(GTK_LABEL(detail_desc), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(info_box), detail_desc, FALSE, FALSE, 0);
    detail_tags = mk_label("", "hint");
    gtk_label_set_ellipsize(GTK_LABEL(detail_tags), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(info_box), detail_tags, FALSE, FALSE, 0);

    GtkWidget* sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(info_box), sep, FALSE, FALSE, 0);
    detail_settings_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_widget_set_hexpand(detail_settings_box, TRUE);
    gtk_box_pack_start(GTK_BOX(info_box), detail_settings_box, FALSE, FALSE, 0);

    detail_settings_scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(detail_settings_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(detail_settings_scroll), TRUE);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(detail_settings_scroll), GTK_SHADOW_NONE);
    gtk_widget_set_hexpand(detail_settings_scroll, TRUE);
    gtk_widget_set_vexpand(detail_settings_scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(detail_settings_scroll), info_box);
    gtk_box_pack_start(GTK_BOX(detail), detail_settings_scroll, TRUE, TRUE, 0);

    GtkWidget* apply_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    monitor_combo = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(monitor_combo, TRUE);
    gtk_box_pack_start(GTK_BOX(apply_row), monitor_combo, TRUE, TRUE, 0);
    apply_button = mk_button("Apply Wallpaper", "primary-button");
    connect_simple(G_OBJECT(apply_button), "clicked", [this]() { library_apply(); });
    gtk_box_pack_start(GTK_BOX(apply_row), apply_button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(detail), apply_row, FALSE, FALSE, 0);

    GtkWidget* action_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    edit_button = mk_button("Edit Scene", "secondary-button");
    add_class(edit_button, "small-button");
    connect_simple(G_OBJECT(edit_button), "clicked", [this]() { library_edit_selected(); });
    gtk_box_pack_start(GTK_BOX(action_row), edit_button, FALSE, FALSE, 0);
    export_button = mk_button("Export", "secondary-button");
    add_class(export_button, "small-button");
    connect_simple(G_OBJECT(export_button), "clicked", [this]() { if (!selected_id.empty()) export_wallpaper_dialog(selected_id, window ? GTK_WIDGET(window) : nullptr); });
    gtk_box_pack_start(GTK_BOX(action_row), export_button, FALSE, FALSE, 0);
    delete_button = mk_button("Delete", "danger-button");
    add_class(delete_button, "small-button");
    connect_simple(G_OBJECT(delete_button), "clicked", [this]() { library_delete_selected(); });
    gtk_box_pack_end(GTK_BOX(action_row), delete_button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(detail), action_row, FALSE, FALSE, 0);

    gtk_widget_show_all(page);
    library_fill_monitor_combo(monitor_combo, true);
    library_rebuild_filters();
    library_rebuild_cards();
    return page;
}

void App::library_rebuild_filters() {
    clear_container(filter_bar);
    const std::vector<std::pair<std::string, std::string>> filters = {
        {"all", "All"}, {"scene", "Scenes"}, {"web", "Web"}, {"video", "Video"}, {"image", "Images"}};
    for (const auto& [id, label] : filters) {
        GtkWidget* b = mk_button(label, "chip-toggle");
        set_class(b, "active", id == active_filter);
        g_object_set_data_full(G_OBJECT(b), "wp-filter", g_strdup(id.c_str()), g_free);
        g_signal_connect(b, "clicked", G_CALLBACK(on_filter_clicked), this);
        gtk_box_pack_start(GTK_BOX(filter_bar), b, FALSE, FALSE, 0);
        gtk_widget_show_all(b);
    }
}

void App::library_rebuild_cards() {
    if (!flowbox) return;
    clear_container(flowbox);
    card_ids.clear();
    std::string query;
    if (search_entry) {
        const char* q = gtk_entry_get_text(GTK_ENTRY(search_entry));
        if (q) query = q;
    }
    auto items = library.list(active_filter, query);
    for (const Wallpaper* w : items) {
        GtkWidget* card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        add_class(card, "card");
        gtk_widget_set_size_request(card, 216, -1);
        g_object_set_data_full(G_OBJECT(card), "wp-id", g_strdup(w->id.c_str()), g_free);

        GdkPixbuf* pb = load_card_thumb(*w, 202, 114);
        GtkWidget* img = gtk_image_new_from_pixbuf(pb);
        if (pb) g_object_unref(pb);
        gtk_box_pack_start(GTK_BOX(card), img, FALSE, FALSE, 0);

        GtkWidget* title_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        GtkWidget* title = mk_label(w->project.title, "card-title");
        gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
        gtk_widget_set_hexpand(title, TRUE);
        gtk_box_pack_start(GTK_BOX(title_row), title, TRUE, TRUE, 0);
        GtkWidget* badge = mk_label(w->builtin ? "BUILT-IN" : "INSTALLED", w->builtin ? "badge badge-builtin" : "badge badge-user");
        gtk_box_pack_end(GTK_BOX(title_row), badge, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(card), title_row, FALSE, FALSE, 0);

        GtkWidget* meta = mk_label(to_upper(w->project.type) + "  \xC2\xB7  " + w->project.author, "card-meta");
        gtk_label_set_ellipsize(GTK_LABEL(meta), PANGO_ELLIPSIZE_END);
        gtk_box_pack_start(GTK_BOX(card), meta, FALSE, FALSE, 0);

        gtk_container_add(GTK_CONTAINER(flowbox), card);
        gtk_widget_show_all(card);
        card_ids.push_back(w->id);
    }
    // Keep the flowbox selection in sync when possible.
    int idx = -1;
    for (std::size_t i = 0; i < card_ids.size(); ++i)
        if (card_ids[i] == selected_id) idx = static_cast<int>(i);
    if (idx >= 0) {
        GtkFlowBoxChild* child = gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(flowbox), idx);
        if (child) gtk_flow_box_select_child(GTK_FLOW_BOX(flowbox), child);
    }
    if (selected_id.empty() && !card_ids.empty()) library_select(card_ids.front(), true);
}

std::map<std::string, SettingValue> App::current_settings_for(const std::string& wid) {
    const Wallpaper* w = library.get(wid);
    if (!w) return {};
    auto it = local_settings.find(wid);
    if (it != local_settings.end()) return w->resolve_settings(it->second);
    return w->resolve_settings(state_wallpaper_settings(*this, wid));
}

void App::library_select(const std::string& id, bool force) {
    const Wallpaper* w = library.get(id);
    if (!w) return;
    if (!force && id == selected_id && preview && preview->wallpaper_id() == id) return;
    selected_id = id;
    int idx = -1;
    for (std::size_t i = 0; i < card_ids.size(); ++i)
        if (card_ids[i] == id) idx = static_cast<int>(i);
    if (idx >= 0 && flowbox) {
        GtkFlowBoxChild* child = gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(flowbox), idx);
        if (child) gtk_flow_box_select_child(GTK_FLOW_BOX(flowbox), child);
    }
    library_update_detail();
}

void App::library_update_detail() {
    const Wallpaper* w = library.get(selected_id);
    if (!w) return;
    gtk_label_set_text(GTK_LABEL(detail_title), w->project.title.c_str());
    std::string meta = to_upper(w->project.type) + "  \xC2\xB7  " + w->project.author;
    if (!w->project.resolution.empty()) meta += "  \xC2\xB7  " + w->project.resolution;
    gtk_label_set_text(GTK_LABEL(detail_meta), meta.c_str());
    gtk_label_set_text(GTK_LABEL(detail_desc), w->project.description.c_str());
    std::string tags;
    for (const auto& t : w->project.tags) {
        if (!tags.empty()) tags += "   ";
        tags += "#" + t;
    }
    gtk_label_set_text(GTK_LABEL(detail_tags), tags.c_str());
    gtk_widget_set_visible(edit_button, w->project.type == "scene");
    gtk_widget_set_visible(delete_button, !w->builtin);
    library_build_settings();
    library_reload_preview();
}

void App::library_build_settings() {
    clear_container(detail_settings_box);
    if (detail_settings_scroll) {
        GtkAdjustment* adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(detail_settings_scroll));
        if (adj) gtk_adjustment_set_value(adj, gtk_adjustment_get_lower(adj));
    }
    const Wallpaper* w = library.get(selected_id);
    if (!w) return;
    updating_controls = true;
    if (w->project.settings.empty()) {
        GtkWidget* hint = mk_label("This wallpaper has no adjustable settings. Drag files onto the window to import more wallpapers.", "hint");
        gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
        gtk_label_set_max_width_chars(GTK_LABEL(hint), 44);
        gtk_box_pack_start(GTK_BOX(detail_settings_box), hint, FALSE, FALSE, 0);
        updating_controls = false;
        gtk_widget_show_all(detail_settings_box);
        return;
    }
    auto values = current_settings_for(selected_id);
    for (const SettingDef& def : w->project.settings) {
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        add_class(row, "settings-row");
        GtkWidget* lbl = mk_label(def.label, "setting-label");
        gtk_box_pack_start(GTK_BOX(row), lbl, FALSE, FALSE, 0);
        SettingValue val = values.count(def.key) ? values[def.key] : normalize_setting_value(def, nullptr);
        if (def.type == "color") {
            std::string hex = std::holds_alternative<std::string>(val) ? std::get<std::string>(val) : def.default_str;
            GtkWidget* hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
            GtkWidget* btn = make_color_button(hex, false);
            gtk_widget_set_halign(btn, GTK_ALIGN_START);
            GtkWidget* entry = gtk_entry_new();
            gtk_entry_set_text(GTK_ENTRY(entry), hex.c_str());
            gtk_entry_set_width_chars(GTK_ENTRY(entry), 8);
            gtk_entry_set_max_length(GTK_ENTRY(entry), 7);
            std::string key = def.key;
            connect_simple(G_OBJECT(btn), "color-set", [this, btn, entry, key]() {
                if (updating_controls) return;
                std::string picked = color_button_get(btn, false);
                gtk_entry_set_text(GTK_ENTRY(entry), picked.c_str());
                library_send_setting(key, picked);
            });
            connect_simple(G_OBJECT(entry), "activate", [this, btn, entry, key]() {
                if (updating_controls) return;
                std::string raw = trim(gtk_entry_get_text(GTK_ENTRY(entry)));
                GdkRGBA c;
                if (!hex_to_rgba(raw, c)) {
                    set_status("Enter a color as #rrggbb, e.g. #a78bfa", -1);
                    return;
                }
                std::string norm = rgba_to_hex(c, false);
                color_button_set(btn, norm);
                gtk_entry_set_text(GTK_ENTRY(entry), norm.c_str());
                library_send_setting(key, norm);
            });
            gtk_box_pack_start(GTK_BOX(hbox), btn, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(hbox), entry, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(row), hbox, FALSE, FALSE, 0);
        } else if (def.type == "range") {
            double v = std::holds_alternative<double>(val) ? std::get<double>(val) : def.default_num;
            GtkWidget* scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, def.min, def.max, def.step);
            gtk_scale_set_draw_value(GTK_SCALE(scale), TRUE);
            int digits = def.step < 0.1 ? (def.step < 0.01 ? 2 : 1) : 0;
            gtk_scale_set_digits(GTK_SCALE(scale), digits);
            gtk_range_set_value(GTK_RANGE(scale), v);
            gtk_widget_set_hexpand(scale, TRUE);
            std::string key = def.key;
            g_signal_connect(scale, "scroll-event", G_CALLBACK(on_settings_scale_scroll), nullptr);
            connect_simple(G_OBJECT(scale), "value-changed", [this, scale, key]() {
                if (updating_controls) return;
                library_send_setting(key, gtk_range_get_value(GTK_RANGE(scale)));
            });
            gtk_box_pack_start(GTK_BOX(row), scale, FALSE, FALSE, 0);
        } else if (def.type == "bool") {
            bool v = std::holds_alternative<bool>(val) ? std::get<bool>(val) : def.default_bool;
            GtkWidget* sw = gtk_switch_new();
            gtk_switch_set_active(GTK_SWITCH(sw), v);
            gtk_widget_set_halign(sw, GTK_ALIGN_START);
            std::string key = def.key;
            connect_switch(sw, [this, key](bool active) {
                if (updating_controls) return;
                library_send_setting(key, active);
            });
            gtk_box_pack_start(GTK_BOX(row), sw, FALSE, FALSE, 0);
        } else if (def.type == "select") {
            GtkWidget* combo = gtk_combo_box_text_new();
            std::string cur = std::holds_alternative<std::string>(val) ? std::get<std::string>(val) : def.default_str;
            for (const auto& opt : def.options) gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo), opt.value.c_str(), opt.label.c_str());
            gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo), cur.c_str());
            std::string key = def.key;
            connect_simple(G_OBJECT(combo), "changed", [this, combo, key]() {
                if (updating_controls) return;
                const gchar* id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo));
                if (id) library_send_setting(key, std::string(id));
            });
            gtk_box_pack_start(GTK_BOX(row), combo, FALSE, FALSE, 0);
        } else {
            GtkWidget* entry = gtk_entry_new();
            if (std::holds_alternative<std::string>(val)) gtk_entry_set_text(GTK_ENTRY(entry), std::get<std::string>(val).c_str());
            std::string key = def.key;
            connect_simple(G_OBJECT(entry), "activate", [this, entry, key]() {
                if (updating_controls) return;
                library_send_setting(key, std::string(gtk_entry_get_text(GTK_ENTRY(entry))));
            });
            gtk_box_pack_start(GTK_BOX(row), entry, FALSE, FALSE, 0);
        }
        gtk_box_pack_start(GTK_BOX(detail_settings_box), row, FALSE, FALSE, 0);
        gtk_widget_show_all(row);
    }
    updating_controls = false;
}

void App::library_reload_preview() {
    if (!preview || selected_id.empty()) return;
    const Wallpaper* w = library.get(selected_id);
    if (!w) return;
    auto values = current_settings_for(selected_id);
    preview->load_wallpaper(*w, values, state_settings(*this).fps_limit, true);
}

void App::library_send_setting(const std::string& key, const SettingValue& value) {
    if (selected_id.empty()) return;
    const Wallpaper* w = library.get(selected_id);
    if (!w) return;
    const SettingDef* def = nullptr;
    for (const auto& d : w->project.settings)
        if (d.key == key) def = &d;
    if (!def) return;
    SettingValue normalized = normalize_setting_value(*def, &value);
    std::string val_json;
    if (std::holds_alternative<std::string>(normalized)) val_json = json_string_escape(std::get<std::string>(normalized));
    else if (std::holds_alternative<bool>(normalized)) val_json = std::get<bool>(normalized) ? "true" : "false";
    else val_json = fmt_double(std::get<double>(normalized));
    std::string req = "{\"cmd\":\"set_wallpaper_setting\",\"wallpaper\":" + json_string_escape(selected_id) +
                      ",\"key\":" + json_string_escape(key) + ",\"value\":" + val_json + "}";
    JDoc out;
    std::string err;
    if (!ui_ipc(req, &out, &err)) {
        set_status("Setting failed: " + err, -1);
        return;
    }
    SettingValue stored = normalized;
    if (auto v = setting_value_from_node(json_object_get_member(out.obj(), "value"))) stored = *v;
    local_settings[selected_id][key] = stored;
    library_reload_preview();
    set_status("Updated " + def->label, 1);
}

void App::library_apply() {
    if (selected_id.empty() || !monitor_combo) return;
    std::string mon = combo_active_id(monitor_combo);
    if (mon.empty()) return;
    const Wallpaper* w = library.get(selected_id);
    std::string req = "{\"cmd\":\"apply\",\"wallpaper\":" + json_string_escape(selected_id) +
                      ",\"monitor\":" + json_string_escape(mon) + "}";
    JDoc out;
    std::string err;
    if (!ui_ipc(req, &out, &err)) {
        set_status("Apply failed: " + err, -1);
        return;
    }
    set_status("Applied " + std::string(w ? w->project.title : selected_id) + (mon == "all" ? " to all monitors" : " to " + mon), 1);
    refresh_state(true);
}

void App::library_fill_monitor_combo(GtkWidget* combo, bool include_all) {
    if (!combo) return;
    std::string prev = combo_active_id(combo);
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(combo));
    if (include_all) gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo), "__all__", "All monitors");
    for (const auto& m : monitors_from_state()) {
        std::string label = m.name + "  -  " + std::to_string(m.width) + "x" + std::to_string(m.height);
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo), m.id.c_str(), label.c_str());
    }
    const std::string want = prev.empty() ? primary_monitor_id() : prev;
    if (!gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo), want.c_str())) {
        if (!gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo), "__all__")) gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
    }
}

std::string App::combo_active_id(GtkWidget* combo) const {
    if (!combo) return "";
    const gchar* id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo));
    if (!id) return "";
    std::string s = id;
    return s == "__all__" ? "all" : s;
}

void App::export_wallpaper_dialog(const std::string& id, GtkWidget* parent) {
    std::string dest = choose_file(parent ? GTK_WINDOW(parent) : nullptr, true, "Export LiveWall Package", id + ".livewall");
    if (dest.empty()) return;
    export_wallpaper_to(id, dest);
}

void App::export_wallpaper_to(const std::string& id, std::string dest, bool show_status) {
    if (dest.empty()) return;
    if (fs::path(dest).extension() != ".livewall") dest += ".livewall";
    std::string req = "{\"cmd\":\"export\",\"id\":" + json_string_escape(id) + ",\"dest\":" + json_string_escape(dest) + "}";
    JDoc out;
    std::string err;
    if (!ui_ipc(req, &out, &err)) {
        if (show_status) set_status("Export failed: " + err, -1);
        return;
    }
    if (show_status) set_status("Exported to " + jstr(out.obj(), "path", dest), 1);
}

void App::import_dialog(bool folder) {
    std::string path = folder ? choose_folder(window ? GTK_WINDOW(window) : nullptr, "Import Web Wallpaper Folder")
                              : choose_file(window ? GTK_WINDOW(window) : nullptr, false, "Import Wallpaper File");
    if (path.empty()) return;
    JDoc out;
    std::string err;
    std::string req = std::string("{\"cmd\":\"") + (folder ? "import_folder" : "import") + "\",\"path\":" + json_string_escape(path) + "}";
    if (!ui_ipc(req, &out, &err)) {
        set_status("Import failed: " + err, -1);
        return;
    }
    library.refresh();
    std::string new_id = jstr(jobj(out.obj(), "wallpaper"), "id");
    selected_id = new_id;
    library_rebuild_cards();
    if (!new_id.empty()) library_select(new_id, true);
    if (current_tab == "share") share_rebuild();
    set_status("Imported " + jstr(jobj(out.obj(), "wallpaper"), "title", new_id), 1);
}

void App::library_delete_selected() {
    const Wallpaper* w = library.get(selected_id);
    if (!w || w->builtin) return;
    std::string id = selected_id;
    std::string title = w->project.title;
    JDoc out;
    std::string err;
    if (!ui_ipc("{\"cmd\":\"delete_wallpaper\",\"id\":" + json_string_escape(id) + "}", &out, &err)) {
        set_status("Delete failed: " + err, -1);
        return;
    }
    local_settings.erase(id);
    selected_id.clear();
    library.refresh();
    library_rebuild_cards();
    refresh_state(true);
    if (current_tab == "share") share_rebuild();
    set_status("Deleted " + title, 1);
}

void App::library_edit_selected() {
    if (selected_id.empty()) return;
    const Wallpaper* w = library.get(selected_id);
    if (!w || w->project.type != "scene") return;
    editor_load_scene_copy(selected_id);
}

} // namespace lw::ui
