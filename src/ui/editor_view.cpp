// Scene editor: layer list, live runtime preview, property sheet, save to library.
#include "ui.h"

#include "core/paths.h"
#include "core/scenefmt.h"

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

JsonObject* obj_of(JsonNode* n) { return (n && JSON_NODE_HOLDS_OBJECT(n)) ? json_node_get_object(n) : nullptr; }

std::string safe_asset_name(const std::string& name) {
    std::string out;
    for (unsigned char c : name) {
        if (std::isalnum(c) || c == '.' || c == '_' || c == '-') out.push_back(static_cast<char>(c));
        else if (c == ' ') out.push_back('-');
    }
    while (!out.empty() && out[0] == '.') out.erase(out.begin());
    return out.empty() ? "image.png" : out;
}

void on_layer_row_selected(GtkListBox* box, GtkListBoxRow* row, gpointer data) {
    (void)box;
    auto* app = static_cast<App*>(data);
    if (app->ed_updating || !row) return;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "layer-index")) - 1;
    if (idx >= 0 && idx != app->editor_selected) app->editor_select_layer(idx);
}

// Creates a new animation object on the layer and returns it.
JsonObject* ensure_animation(JsonObject* layer) {
    JsonObject* anim = jobj(layer, "animation");
    if (anim) return anim;
    JsonNode* n = jn_object();
    JsonObject* o = json_node_get_object(n);
    j_set_string(o, "type", "none");
    j_set_double(o, "amount", 0.0);
    j_set_double(o, "speed", 1.0);
    j_set_double(o, "phase", 0.0);
    j_set_node(layer, "animation", n);
    return o;
}

} // namespace

// ------------------------------------------------------------------ page
GtkWidget* App::build_editor_page() {
    GtkWidget* page = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);

    // ---- left: metadata + layers
    GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    add_class(left, "side-panel");
    gtk_widget_set_size_request(left, 258, -1);
    gtk_box_pack_start(GTK_BOX(page), left, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left), mk_label("SCENE", "section-title"), FALSE, FALSE, 0);
    ed_title_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ed_title_entry), "Scene title");
    gtk_entry_set_text(GTK_ENTRY(ed_title_entry), editor_title.c_str());
    connect_simple(G_OBJECT(ed_title_entry), "changed", [this]() {
        const char* t = gtk_entry_get_text(GTK_ENTRY(ed_title_entry));
        editor_title = t ? t : "";
    });
    gtk_box_pack_start(GTK_BOX(left), ed_title_entry, FALSE, FALSE, 0);
    ed_author_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ed_author_entry), "Author");
    gtk_entry_set_text(GTK_ENTRY(ed_author_entry), editor_author.c_str());
    connect_simple(G_OBJECT(ed_author_entry), "changed", [this]() {
        const char* t = gtk_entry_get_text(GTK_ENTRY(ed_author_entry));
        editor_author = t ? t : "";
    });
    gtk_box_pack_start(GTK_BOX(left), ed_author_entry, FALSE, FALSE, 0);
    ed_desc_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ed_desc_entry), "Short description");
    gtk_entry_set_text(GTK_ENTRY(ed_desc_entry), editor_desc.c_str());
    connect_simple(G_OBJECT(ed_desc_entry), "changed", [this]() {
        const char* t = gtk_entry_get_text(GTK_ENTRY(ed_desc_entry));
        editor_desc = t ? t : "";
    });
    gtk_box_pack_start(GTK_BOX(left), ed_desc_entry, FALSE, FALSE, 0);

    GtkWidget* sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(left), sep, FALSE, FALSE, 0);
    GtkWidget* lrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_pack_start(GTK_BOX(lrow), mk_label("LAYERS", "section-title"), FALSE, FALSE, 0);
    gtk_widget_set_hexpand(lrow, TRUE);
    GtkWidget* new_btn = mk_button("New Scene", "ghost-button");
    add_class(new_btn, "small-button");
    connect_simple(G_OBJECT(new_btn), "clicked", [this]() { editor_new_scene(); });
    gtk_box_pack_end(GTK_BOX(lrow), new_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left), lrow, FALSE, FALSE, 0);

    GtkWidget* add1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget* add2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    const std::vector<std::string> layer_types = {"image", "text", "shape", "particles", "clock"};
    for (std::size_t i = 0; i < layer_types.size(); ++i) {
        std::string t = layer_types[i];
        std::string label = t == "image" ? "+ Image" : t == "text" ? "+ Text" : t == "shape" ? "+ Shape" : t == "particles" ? "+ Particles" : "+ Clock";
        GtkWidget* b = mk_button(label, "secondary-button");
        add_class(b, "small-button");
        connect_simple(G_OBJECT(b), "clicked", [this, t]() { editor_add_layer(t); });
        gtk_box_pack_start(GTK_BOX(i < 3 ? add1 : add2), b, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(left), add1, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left), add2, FALSE, FALSE, 0);

    ed_layers_box = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(ed_layers_box), GTK_SELECTION_SINGLE);
    g_signal_connect(ed_layers_box, "row-selected", G_CALLBACK(on_layer_row_selected), this);
    gtk_box_pack_start(GTK_BOX(left), mk_scrolled(ed_layers_box, false), TRUE, TRUE, 0);

    GtkWidget* lay_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget* up = mk_button("Up", "secondary-button");
    add_class(up, "small-button");
    connect_simple(G_OBJECT(up), "clicked", [this]() { editor_move_layer(-1); });
    gtk_box_pack_start(GTK_BOX(lay_actions), up, FALSE, FALSE, 0);
    GtkWidget* down = mk_button("Down", "secondary-button");
    add_class(down, "small-button");
    connect_simple(G_OBJECT(down), "clicked", [this]() { editor_move_layer(1); });
    gtk_box_pack_start(GTK_BOX(lay_actions), down, FALSE, FALSE, 0);
    GtkWidget* dup = mk_button("Duplicate", "secondary-button");
    add_class(dup, "small-button");
    connect_simple(G_OBJECT(dup), "clicked", [this]() { editor_duplicate_layer(); });
    gtk_box_pack_start(GTK_BOX(lay_actions), dup, FALSE, FALSE, 0);
    GtkWidget* del = mk_button("Delete", "danger-button");
    add_class(del, "small-button");
    connect_simple(G_OBJECT(del), "clicked", [this]() { editor_delete_layer(); });
    gtk_box_pack_start(GTK_BOX(lay_actions), del, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left), lay_actions, FALSE, FALSE, 0);

    ed_save_button = mk_button("Save Scene to Library", "primary-button");
    connect_simple(G_OBJECT(ed_save_button), "clicked", [this]() { editor_save(); });
    gtk_box_pack_start(GTK_BOX(left), ed_save_button, FALSE, FALSE, 0);
    ed_status_label = mk_label("Create layers, tweak them live, then save to your library.", "hint");
    gtk_label_set_line_wrap(GTK_LABEL(ed_status_label), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(ed_status_label), 30);
    gtk_box_pack_start(GTK_BOX(left), ed_status_label, FALSE, FALSE, 0);

    // ---- center: live preview
    GtkWidget* center = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_hexpand(center, TRUE);
    gtk_widget_set_margin_start(center, 12);
    gtk_widget_set_margin_end(center, 12);
    gtk_widget_set_margin_top(center, 12);
    gtk_widget_set_margin_bottom(center, 10);
    gtk_box_pack_start(GTK_BOX(page), center, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(center), mk_label("LIVE PREVIEW  -  1920x1080 LOGICAL CANVAS, SCALED TO COVER", "section-title"), FALSE, FALSE, 0);
    ed_preview_holder = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_size_request(ed_preview_holder, 560, 315);
    gtk_widget_set_halign(ed_preview_holder, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(ed_preview_holder, GTK_ALIGN_START);
    add_class(ed_preview_holder, "preview-frame");
    ed_preview = std::make_unique<engine::WallpaperView>(false, preview_hw, true);
    gtk_box_pack_start(GTK_BOX(ed_preview_holder), ed_preview->widget(), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(center), ed_preview_holder, FALSE, FALSE, 0);
    GtkWidget* hint = mk_label(
        "The preview runs the real scene runtime. Image layers are copied into the wallpaper package when you save. "
        "Text layers support {hm}, {time}, {date}, {weekday}, {ampm} tokens; layers without $setting bindings simply use their own values.", "hint");
    gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(hint), 80);
    gtk_box_pack_start(GTK_BOX(center), hint, FALSE, FALSE, 0);

    // ---- right: properties
    GtkWidget* right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    add_class(right, "side-panel-right");
    gtk_widget_set_size_request(right, 330, -1);
    gtk_box_pack_start(GTK_BOX(page), right, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right), mk_label("PROPERTIES", "section-title"), FALSE, FALSE, 0);
    ed_props_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_pack_start(GTK_BOX(right), mk_scrolled(ed_props_box, false), TRUE, TRUE, 0);
    return page;
}

// ------------------------------------------------------------------ scene state
JsonArray* App::editor_layers() const {
    if (!editor_scene.is_object()) return nullptr;
    JsonNode* n = json_object_get_member(editor_scene.obj(), "layers");
    return (n && JSON_NODE_HOLDS_ARRAY(n)) ? json_node_get_array(n) : nullptr;
}

int App::editor_layer_count() const {
    JsonArray* arr = editor_layers();
    return arr ? static_cast<int>(json_array_get_length(arr)) : 0;
}

JsonObject* App::editor_selected_layer() const {
    JsonArray* arr = editor_layers();
    if (!arr || editor_selected < 0 || static_cast<guint>(editor_selected) >= json_array_get_length(arr)) return nullptr;
    return obj_of(json_array_get_element(arr, static_cast<guint>(editor_selected)));
}

std::string App::editor_next_layer_id(const std::string& type) const {
    std::vector<std::string> ids;
    JsonArray* arr = editor_layers();
    if (arr) {
        for (guint i = 0; i < json_array_get_length(arr); ++i) {
            JsonObject* o = obj_of(json_array_get_element(arr, i));
            if (o) ids.push_back(jstr(o, "id"));
        }
    }
    for (int n = 1; n < 10000; ++n) {
        std::string cand = type + "-" + std::to_string(n);
        if (std::find(ids.begin(), ids.end(), cand) == ids.end()) return cand;
    }
    return type + "-x";
}

static void set_new_asset_dir(App* app) {
    std::error_code ec;
    if (!app->editor_asset_dir.empty() && path_within(paths::cache_dir() / "editor-assets", app->editor_asset_dir)) {
        fs::remove_all(app->editor_asset_dir, ec);
    }
    app->editor_asset_dir = paths::cache_dir() / "editor-assets" / random_hex(6);
    fs::create_directories(app->editor_asset_dir / "assets", ec);
}

void App::editor_ensure_initialized() {
    if (editor_initialized) return;
    editor_initialized = true;
    editor_new_scene();
}

void App::editor_new_scene() {
    editor_initialized = true;
    editor_scene = JDoc(scene::new_scene_node());
    editor_settings = JDoc::array();
    editor_title = "My Scene";
    editor_author = "You";
    editor_desc = "Created with the LiveWall scene editor.";
    editor_selected = 0;
    editor_assets.clear();
    set_new_asset_dir(this);
    if (ed_title_entry) gtk_entry_set_text(GTK_ENTRY(ed_title_entry), editor_title.c_str());
    if (ed_author_entry) gtk_entry_set_text(GTK_ENTRY(ed_author_entry), editor_author.c_str());
    if (ed_desc_entry) gtk_entry_set_text(GTK_ENTRY(ed_desc_entry), editor_desc.c_str());
    if (ed_status_label) gtk_label_set_text(GTK_LABEL(ed_status_label), "New scene ready. Add layers and edit their properties.");
    editor_rebuild_layers();
    editor_build_props();
    editor_refresh_preview_now();
}

void App::editor_load_scene_copy(const std::string& wallpaper_id) {
    const Wallpaper* w = library.get(wallpaper_id);
    if (!w || w->project.type != "scene") return;
    editor_initialized = true;
    try {
        JsonNode* loaded = library.load_scene_node(wallpaper_id);
        if (!loaded || !JSON_NODE_HOLDS_OBJECT(loaded)) throw Error("scene is not a JSON object");
        editor_scene = JDoc(loaded);
    } catch (const std::exception& exc) {
        set_status(std::string("Cannot open scene: ") + exc.what(), -1);
        return;
    }
    editor_title = w->project.title + " Copy";
    editor_author = w->project.author;
    editor_desc = w->project.description;
    // Preserve the wallpaper's adjustable setting definitions so colours like
    // "$accent" in the scene keep resolving in the saved copy.
    editor_settings = JDoc::array();
    if (!w->project.settings.empty()) {
        JDoc pdoc = project_to_json(w->project);
        if (JsonNode* sn = json_object_get_member(pdoc.obj(), "settings")) {
            if (JSON_NODE_HOLDS_ARRAY(sn)) editor_settings = JDoc(json_node_copy(sn));
        }
    }
    editor_assets.clear();
    set_new_asset_dir(this);
    JsonArray* arr = editor_layers();
    if (arr) {
        for (guint i = 0; i < json_array_get_length(arr); ++i) {
            JsonObject* lo = obj_of(json_array_get_element(arr, i));
            if (!lo || jstr(lo, "type") != "image") continue;
            std::string src = jstr(lo, "src");
            if (src.empty()) continue;
            fs::path from = w->root / fs::path(src);
            std::error_code ec;
            if (!fs::is_regular_file(from, ec)) continue;
            fs::path to = editor_asset_dir / fs::path(src);
            fs::create_directories(to.parent_path(), ec);
            fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
            if (!ec) editor_assets[src] = to;
        }
    }
    editor_selected = editor_layer_count() > 0 ? 0 : -1;
    if (ed_title_entry) gtk_entry_set_text(GTK_ENTRY(ed_title_entry), editor_title.c_str());
    if (ed_author_entry) gtk_entry_set_text(GTK_ENTRY(ed_author_entry), editor_author.c_str());
    if (ed_desc_entry) gtk_entry_set_text(GTK_ENTRY(ed_desc_entry), editor_desc.c_str());
    if (ed_status_label) gtk_label_set_text(GTK_LABEL(ed_status_label), "Editing a copy - saving creates a new wallpaper.");
    editor_rebuild_layers();
    editor_build_props();
    editor_schedule_preview();
    if (current_tab != "editor") switch_tab("editor");
}

void App::editor_rebuild_layers() {
    if (!ed_layers_box) return;
    ed_updating = true;
    clear_box(ed_layers_box);
    JsonArray* arr = editor_layers();
    GtkListBoxRow* to_select = nullptr;
    if (arr) {
        for (guint i = 0; i < json_array_get_length(arr); ++i) {
            JsonObject* lo = obj_of(json_array_get_element(arr, i));
            if (!lo) continue;
            GtkWidget* row = gtk_list_box_row_new();
            GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
            add_class(box, "playlist-row");
            std::string name = jstr(lo, "name", jstr(lo, "id", "Layer"));
            std::string type = jstr(lo, "type", "?");
            GtkWidget* nl = mk_label(name, "setting-label");
            gtk_label_set_ellipsize(GTK_LABEL(nl), PANGO_ELLIPSIZE_END);
            gtk_widget_set_hexpand(nl, TRUE);
            GtkWidget* tl = mk_label(to_upper(type), "card-meta");
            gtk_box_pack_start(GTK_BOX(box), nl, TRUE, TRUE, 0);
            gtk_box_pack_end(GTK_BOX(box), tl, FALSE, FALSE, 0);
            gtk_container_add(GTK_CONTAINER(row), box);
            g_object_set_data(G_OBJECT(row), "layer-index", GINT_TO_POINTER(static_cast<int>(i) + 1));
            gtk_container_add(GTK_CONTAINER(ed_layers_box), row);
            gtk_widget_show_all(row);
            if (static_cast<int>(i) == editor_selected) to_select = GTK_LIST_BOX_ROW(row);
        }
    }
    if (to_select) gtk_list_box_select_row(GTK_LIST_BOX(ed_layers_box), to_select);
    else gtk_list_box_unselect_all(GTK_LIST_BOX(ed_layers_box));
    ed_updating = false;
}

void App::editor_select_layer(int index) {
    if (index < 0 || index >= editor_layer_count()) return;
    editor_selected = index;
    if (ed_layers_box) {
        ed_updating = true;
        GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(ed_layers_box), index);
        if (row) gtk_list_box_select_row(GTK_LIST_BOX(ed_layers_box), row);
        ed_updating = false;
    }
    editor_build_props();
}

// ------------------------------------------------------------------ properties
void App::editor_build_props() {
    if (!ed_props_box) return;
    ed_updating = true;
    clear_box(ed_props_box);

    auto add_row = [&](const std::string& label, GtkWidget* control) {
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
        add_class(box, "settings-row");
        gtk_box_pack_start(GTK_BOX(box), mk_label(label, "setting-label"), FALSE, FALSE, 0);
        gtk_widget_set_halign(control, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(box), control, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(ed_props_box), box, FALSE, FALSE, 0);
        gtk_widget_show_all(box);
    };

    // Scene background
    {
        std::string bg = editor_scene.is_object() ? jstr(editor_scene.obj(), "background", "#0b1026") : "#0b1026";
        GtkWidget* cb = make_color_button(bg, false);
        connect_simple(G_OBJECT(cb), "color-set", [this, cb]() {
            if (ed_updating || !editor_scene.is_object()) return;
            j_set_string(editor_scene.obj(), "background", color_button_get(cb, false));
            editor_schedule_preview();
        });
        add_row("Scene Background", cb);
    }

    JsonObject* layer = editor_selected_layer();
    if (!layer) {
        GtkWidget* hint = mk_label("Select a layer on the left, or add a new layer, to edit its properties.", "hint");
        gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
        gtk_label_set_max_width_chars(GTK_LABEL(hint), 36);
        gtk_box_pack_start(GTK_BOX(ed_props_box), hint, FALSE, FALSE, 0);
        gtk_widget_show_all(ed_props_box);
        ed_updating = false;
        return;
    }
    std::string type = jstr(layer, "type", "text");
    GtkWidget* sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(ed_props_box), sep, FALSE, FALSE, 0);

    // Name
    {
        GtkWidget* e = gtk_entry_new();
        gtk_entry_set_text(GTK_ENTRY(e), jstr(layer, "name", "").c_str());
        connect_simple(G_OBJECT(e), "changed", [this, e, layer]() {
            if (ed_updating) return;
            const char* t = gtk_entry_get_text(GTK_ENTRY(e));
            j_set_string(layer, "name", t ? t : "");
        });
        connect_simple(G_OBJECT(e), "activate", [this]() { editor_rebuild_layers(); });
        add_row("Layer Name (Enter to refresh the list)", e);
    }

    // generic numeric setter
    auto add_num = [&](const std::string& label, const char* key, double def, double lo, double hi, double step, int digits) {
        GtkWidget* sp = mk_spin(jdouble(layer, key, def), lo, hi, step, digits);
        connect_simple(G_OBJECT(sp), "value-changed", [this, sp, layer, key]() {
            if (ed_updating) return;
            j_set_double(layer, key, gtk_spin_button_get_value(GTK_SPIN_BUTTON(sp)));
            editor_schedule_preview();
        });
        add_row(label, sp);
    };
    auto add_color = [&](const std::string& label, const char* key, const std::string& def, bool with_alpha) {
        std::string val = jstr(layer, key, def);
        GtkWidget* cb = make_color_button(val, with_alpha);
        connect_simple(G_OBJECT(cb), "color-set", [this, cb, layer, key, with_alpha]() {
            if (ed_updating) return;
            j_set_string(layer, key, color_button_get(cb, with_alpha));
            editor_schedule_preview();
        });
        add_row(label, cb);
    };
    auto add_text = [&](const std::string& label, const char* key, const std::string& def, bool multiline = false) {
        GtkWidget* e = multiline ? gtk_entry_new() : gtk_entry_new();
        gtk_entry_set_text(GTK_ENTRY(e), jstr(layer, key, def).c_str());
        gtk_entry_set_width_chars(GTK_ENTRY(e), 26);
        connect_simple(G_OBJECT(e), "changed", [this, e, layer, key]() {
            if (ed_updating) return;
            const char* t = gtk_entry_get_text(GTK_ENTRY(e));
            j_set_string(layer, key, t ? t : "");
            editor_schedule_preview();
        });
        add_row(label, e);
    };
    auto add_combo = [&](const std::string& label, const char* key, const std::vector<std::string>& options, const std::string& cur) {
        GtkWidget* combo = gtk_combo_box_text_new();
        for (const auto& o : options) gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo), o.c_str(), o.c_str());
        if (!gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo), cur.c_str())) gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
        connect_simple(G_OBJECT(combo), "changed", [this, combo, layer, key]() {
            if (ed_updating) return;
            const gchar* id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo));
            if (id) {
                j_set_string(layer, key, id);
                editor_schedule_preview();
            }
        });
        add_row(label, combo);
    };

    add_num("Position X", "x", 960, -20000, 20000, 5, 0);
    add_num("Position Y", "y", 540, -20000, 20000, 5, 0);
    add_num("Opacity (0-1)", "opacity", 1.0, 0.0, 1.0, 0.02, 2);
    add_num("Rotation (degrees)", "rotation", 0.0, -3600, 3600, 1, 1);
    add_num("Mouse Parallax (-2..2)", "parallax", 0.0, -2.0, 2.0, 0.05, 2);
    {
        GtkWidget* sw = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(sw), jbool(layer, "visible", true));
        connect_switch(sw, [this, layer](bool active) {
            if (ed_updating) return;
            j_set_bool(layer, "visible", active);
            editor_schedule_preview();
        });
        add_row("Visible", sw);
    }

    // type specific
    if (type == "image") {
        std::string src = jstr(layer, "src", "");
        GtkWidget* src_label = mk_label("Image: " + src, "hint");
        gtk_label_set_ellipsize(GTK_LABEL(src_label), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(src_label), 36);
        gtk_box_pack_start(GTK_BOX(ed_props_box), src_label, FALSE, FALSE, 0);
        GtkWidget* choose = mk_button("Choose Image...", "secondary-button");
        int idx = editor_selected;
        connect_simple(G_OBJECT(choose), "clicked", [this, idx]() { editor_choose_image(idx); });
        add_row("Replace image file", choose);
        add_num("Width", "width", 640, 1, 20000, 10, 0);
        add_num("Height", "height", 360, 1, 20000, 10, 0);
        add_combo("Image Fit", "fit", {"cover", "contain", "stretch"}, jstr(layer, "fit", "cover"));
    } else if (type == "text") {
        add_text("Text", "text", "LiveWall");
        add_num("Font Size", "size", 96, 4, 800, 2, 0);
        add_color("Text Color", "color", "#ffffff", false);
        add_text("Font Family", "font", "sans-serif");
        add_num("Font Weight (100-900)", "weight", 600, 100, 900, 100, 0);
        add_combo("Alignment", "align", {"center", "left", "right"}, jstr(layer, "align", "center"));
        GtkWidget* sw = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(sw), jbool(layer, "shadow", false));
        connect_switch(sw, [this, layer](bool active) {
            if (ed_updating) return;
            j_set_bool(layer, "shadow", active);
            editor_schedule_preview();
        });
        add_row("Drop Shadow", sw);
    } else if (type == "shape") {
        add_combo("Shape", "shape", {"rect", "circle", "ring", "triangle", "line"}, jstr(layer, "shape", "rect"));
        add_num("Width", "width", 420, 1, 20000, 10, 0);
        add_num("Height", "height", 240, 1, 20000, 10, 0);
        add_color("Fill Color", "color", "#7c5cff", false);
        add_num("Corner Radius (rect)", "radius", 24, 0, 20000, 2, 0);
        add_num("Stroke Width (ring/line)", "strokeWidth", 12, 0, 5000, 1, 0);
        JsonNode* gn = json_object_get_member(layer, "gradient");
        bool has_grad = gn && JSON_NODE_HOLDS_ARRAY(gn) && json_array_get_length(json_node_get_array(gn)) == 2;
        {
            GtkWidget* sw = gtk_switch_new();
            gtk_switch_set_active(GTK_SWITCH(sw), has_grad);
            connect_switch(sw, [this, layer](bool active) {
                if (ed_updating) return;
                if (active) {
                    std::string c0 = jstr(layer, "color", "#7c5cff");
                    std::vector<std::string> cols = {c0, "#22d3ee"};
                    j_set_node(layer, "gradient", jn_str_array(cols));
                    if (!jhas(layer, "gradientAngle")) j_set_double(layer, "gradientAngle", 180.0);
                } else {
                    j_set_null(layer, "gradient");
                }
                editor_schedule_preview();
            });
            add_row("Use Linear Gradient (reselect layer to edit stops)", sw);
        }
        if (has_grad) {
            JsonArray* ga = json_node_get_array(gn);
            const gchar* c0raw = json_array_get_string_element(ga, 0);
            const gchar* c1raw = json_array_get_string_element(ga, 1);
            GtkWidget* g1 = make_color_button(c0raw ? c0raw : "#7c5cff", false);
            connect_simple(G_OBJECT(g1), "color-set", [this, g1, layer]() {
                if (ed_updating) return;
                JsonNode* n = json_object_get_member(layer, "gradient");
                if (n && JSON_NODE_HOLDS_ARRAY(n)) {
                    JsonArray* a = json_node_get_array(n);
                    std::string c0 = color_button_get(g1, false);
                    std::string c1 = json_array_get_string_element(a, 1) ? json_array_get_string_element(a, 1) : "#22d3ee";
                    std::vector<std::string> cols = {c0, c1};
                    j_set_node(layer, "gradient", jn_str_array(cols));
                    editor_schedule_preview();
                }
            });
            add_row("Gradient Start", g1);
            GtkWidget* g2 = make_color_button(c1raw ? c1raw : "#22d3ee", false);
            connect_simple(G_OBJECT(g2), "color-set", [this, g2, layer]() {
                if (ed_updating) return;
                JsonNode* n = json_object_get_member(layer, "gradient");
                if (n && JSON_NODE_HOLDS_ARRAY(n)) {
                    JsonArray* a = json_node_get_array(n);
                    std::string c0 = json_array_get_string_element(a, 0) ? json_array_get_string_element(a, 0) : "#7c5cff";
                    std::string c1 = color_button_get(g2, false);
                    std::vector<std::string> cols = {c0, c1};
                    j_set_node(layer, "gradient", jn_str_array(cols));
                    editor_schedule_preview();
                }
            });
            add_row("Gradient End", g2);
            add_num("Gradient Angle (degrees)", "gradientAngle", 180, -3600, 3600, 5, 0);
        }
    } else if (type == "particles") {
        add_num("Field Width", "width", 1920, 50, 20000, 10, 0);
        add_num("Field Height", "height", 1080, 50, 20000, 10, 0);
        {
            GtkWidget* sp = mk_spin(jint(layer, "count", 80), 1, 2000, 5, 0);
            connect_simple(G_OBJECT(sp), "value-changed", [this, sp, layer]() {
                if (ed_updating) return;
                j_set_int(layer, "count", static_cast<int64_t>(gtk_spin_button_get_value(GTK_SPIN_BUTTON(sp))));
                editor_schedule_preview();
            });
            add_row("Particle Count", sp);
        }
        add_color("Particle Color", "color", "#ffffff", false);
        add_num("Particle Size", "size", 3.0, 0.2, 500, 0.5, 1);
        add_num("Speed (px/s)", "speed", 20, -5000, 5000, 1, 1);
        add_num("Drift", "drift", 20, 0, 5000, 1, 1);
        add_num("Direction (degrees)", "direction", 90, -360, 360, 5, 0);
        add_num("Spread (degrees)", "spread", 180, 0, 360, 5, 0);
        add_num("Gravity", "gravity", 0, -500, 500, 1, 1);
        add_num("Glow / Blur", "blur", 0, 0, 200, 1, 1);
        {
            GtkWidget* sp = mk_spin(jint(layer, "seed", 1), 0, 2147483647, 1, 0);
            connect_simple(G_OBJECT(sp), "value-changed", [this, sp, layer]() {
                if (ed_updating) return;
                j_set_int(layer, "seed", static_cast<int64_t>(gtk_spin_button_get_value(GTK_SPIN_BUTTON(sp))));
                editor_schedule_preview();
            });
            add_row("Random Seed", sp);
        }
        GtkWidget* sw = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(sw), jbool(layer, "twinkle", false));
        connect_switch(sw, [this, layer](bool active) {
            if (ed_updating) return;
            j_set_bool(layer, "twinkle", active);
            editor_schedule_preview();
        });
        add_row("Twinkle", sw);
    } else if (type == "clock") {
        add_num("Width", "width", 360, 20, 4000, 10, 0);
        add_num("Height", "height", 360, 20, 4000, 10, 0);
        add_color("Hands and Ticks Color", "color", "#ffffff", false);
        add_color("Clock Face Color", "faceColor", "#0b1026cc", true);
        GtkWidget* sw = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(sw), jbool(layer, "showSeconds", true));
        connect_switch(sw, [this, layer](bool active) {
            if (ed_updating) return;
            j_set_bool(layer, "showSeconds", active);
            editor_schedule_preview();
        });
        add_row("Show Seconds Hand", sw);
    }

    // Animation section
    GtkWidget* sep2 = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(ed_props_box), sep2, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ed_props_box), mk_label("ANIMATION", "section-title"), FALSE, FALSE, 0);
    JsonObject* anim = ensure_animation(layer);
    {
        GtkWidget* combo = gtk_combo_box_text_new();
        for (const char* a : scene::kAnimationTypes) gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo), a, a);
        std::string cur = jstr(anim, "type", "none");
        if (!gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo), cur.c_str())) gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
        connect_simple(G_OBJECT(combo), "changed", [this, combo, layer]() {
            if (ed_updating) return;
            JsonObject* a = ensure_animation(layer);
            const gchar* id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo));
            if (id) {
                j_set_string(a, "type", id);
                editor_schedule_preview();
            }
        });
        add_row("Animation Type", combo);
    }
    auto add_anim_num = [&](const std::string& label, const char* key, double def, double lo, double hi, double step, int digits) {
        GtkWidget* sp = mk_spin(jdouble(anim, key, def), lo, hi, step, digits);
        connect_simple(G_OBJECT(sp), "value-changed", [this, sp, layer, key]() {
            if (ed_updating) return;
            JsonObject* a = ensure_animation(layer);
            j_set_double(a, key, gtk_spin_button_get_value(GTK_SPIN_BUTTON(sp)));
            editor_schedule_preview();
        });
        add_row(label, sp);
    };
    add_anim_num("Animation Amount", "amount", 0.0, -10000, 10000, 1, 2);
    add_anim_num("Animation Speed", "speed", 1.0, 0.0, 50, 0.05, 2);
    add_anim_num("Animation Phase (0-1)", "phase", 0.0, 0.0, 1.0, 0.05, 2);

    gtk_widget_show_all(ed_props_box);
    ed_updating = false;
}

void App::editor_set_layer_field(const std::string& key, JsonNode* value_owned) {
    JsonObject* layer = editor_selected_layer();
    if (!layer) {
        if (value_owned) json_node_unref(value_owned);
        return;
    }
    j_set_node(layer, key.c_str(), value_owned);
}

// ------------------------------------------------------------------ preview
void App::editor_schedule_preview() {
    if (ed_refresh_source) return;
    ed_refresh_source = g_timeout_add(140, [](gpointer data) -> gboolean {
        auto* app = static_cast<App*>(data);
        app->ed_refresh_source = 0;
        app->editor_refresh_preview_now();
        return G_SOURCE_REMOVE;
    }, this);
}

void App::editor_refresh_preview_now() {
    if (!ed_preview || !editor_scene.is_object()) return;
    // The preview renderer is only kept alive while the Editor tab is visible.
    if (current_tab != "editor") return;
    if (editor_asset_dir.empty()) set_new_asset_dir(this);
    std::string base = file_uri(editor_asset_dir);
    if (base.empty() || base.back() != '/') base.push_back('/');
    int fps = state_settings(*this).fps_limit;
    // Default values for the scene's adjustable settings (e.g. accent colour).
    JDoc defaults = JDoc::object();
    if (editor_settings.is_array()) {
        JsonArray* arr = editor_settings.arr();
        for (guint i = 0; i < json_array_get_length(arr); ++i) {
            JsonNode* item = json_array_get_element(arr, i);
            if (!item || !JSON_NODE_HOLDS_OBJECT(item)) continue;
            JsonObject* o = json_node_get_object(item);
            std::string key = jstr(o, "key");
            if (key.empty()) continue;
            if (JsonNode* def = json_object_get_member(o, "default")) {
                if (!JSON_NODE_HOLDS_NULL(def)) j_set_node(defaults.obj(), key.c_str(), json_node_copy(def));
            }
        }
    }
    ed_preview->load_scene(editor_scene.dump(false), defaults.obj(), base, fps, "Editor Preview", false);
}

// ------------------------------------------------------------------ layer ops
void App::editor_add_layer(const std::string& type) {
    if (!editor_scene.is_object()) editor_new_scene();
    JsonArray* arr = editor_layers();
    if (!arr) return;
    int count = editor_layer_count();
    JsonNode* node = scene::new_layer_node(type, count);
    JsonObject* lo = obj_of(node);
    std::string id = editor_next_layer_id(type);
    j_set_string(lo, "id", id);
    std::string display = type == "image" ? "Image" : type == "text" ? "Text" : type == "shape" ? "Shape" : type == "particles" ? "Particles" : "Clock";
    j_set_string(lo, "name", display + " " + std::to_string(count + 1));
    if (type == "image") {
        std::string path = choose_file(window ? GTK_WINDOW(window) : nullptr, false, "Choose Image for Layer");
        if (path.empty()) {
            json_node_unref(node);
            return;
        }
        std::error_code ec;
        fs::create_directories(editor_asset_dir / "assets", ec);
        std::string fname = safe_asset_name(base_name(path));
        std::string rel = "assets/" + id + "-" + fname;
        int suffix = 2;
        while (fs::exists(editor_asset_dir / rel, ec)) rel = "assets/" + id + "-" + std::to_string(suffix++) + "-" + fname;
        fs::create_directories((editor_asset_dir / rel).parent_path(), ec);
        fs::copy_file(path, editor_asset_dir / rel, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            set_status("Could not copy image: " + ec.message(), -1);
            json_node_unref(node);
            return;
        }
        j_set_string(lo, "src", rel);
        editor_assets[rel] = path;
    }
    json_array_add_element(arr, node);
    editor_selected = count;
    editor_rebuild_layers();
    editor_build_props();
    editor_schedule_preview();
    set_status("Added " + display + " layer", 1);
}

void App::editor_delete_layer() {
    JsonArray* arr = editor_layers();
    if (!arr || editor_selected < 0 || static_cast<guint>(editor_selected) >= json_array_get_length(arr)) return;
    guint n = json_array_get_length(arr);
    JsonNode* new_arr = jn_array();
    JsonArray* na = json_node_get_array(new_arr);
    int ns = -1;
    for (guint i = 0; i < n; ++i) {
        if (static_cast<int>(i) == editor_selected) continue;
        JsonNode* copy = json_node_copy(json_array_get_element(arr, i));
        json_array_add_element(na, copy);
    }
    j_set_node(editor_scene.obj(), "layers", new_arr);
    if (n <= 1) ns = -1;
    else ns = std::min(editor_selected, static_cast<int>(n) - 2);
    editor_selected = ns;
    editor_rebuild_layers();
    editor_build_props();
    editor_schedule_preview();
}

void App::editor_move_layer(int dir) {
    JsonArray* arr = editor_layers();
    if (!arr) return;
    int n = static_cast<int>(json_array_get_length(arr));
    int other = editor_selected + dir;
    if (editor_selected < 0 || editor_selected >= n || other < 0 || other >= n) return;
    std::vector<JsonNode*> copies;
    for (int i = 0; i < n; ++i) copies.push_back(json_node_copy(json_array_get_element(arr, static_cast<guint>(i))));
    std::swap(copies[static_cast<std::size_t>(editor_selected)], copies[static_cast<std::size_t>(other)]);
    JsonNode* new_arr = jn_array();
    JsonArray* na = json_node_get_array(new_arr);
    for (JsonNode* c : copies) json_array_add_element(na, c);
    j_set_node(editor_scene.obj(), "layers", new_arr);
    editor_selected = other;
    editor_rebuild_layers();
    editor_build_props();
    editor_schedule_preview();
}

void App::editor_duplicate_layer() {
    JsonArray* arr = editor_layers();
    JsonObject* src = editor_selected_layer();
    if (!arr || !src) return;
    std::string type = jstr(src, "type", "text");
    std::string new_id = editor_next_layer_id(type);
    JsonNode* copy_node = json_node_copy(json_array_get_element(arr, static_cast<guint>(editor_selected)));
    JsonObject* copy = obj_of(copy_node);
    j_set_string(copy, "id", new_id);
    j_set_string(copy, "name", jstr(src, "name", "Layer") + " copy");
    // Image layers can safely share the same asset path.
    int n = static_cast<int>(json_array_get_length(arr));
    JsonNode* new_arr = jn_array();
    JsonArray* na = json_node_get_array(new_arr);
    for (int i = 0; i < n; ++i) {
        json_array_add_element(na, json_node_copy(json_array_get_element(arr, static_cast<guint>(i))));
        if (i == editor_selected) json_array_add_element(na, copy_node);
    }
    j_set_node(editor_scene.obj(), "layers", new_arr);
    editor_selected += 1;
    editor_rebuild_layers();
    editor_build_props();
    editor_schedule_preview();
    set_status("Duplicated layer", 1);
}

void App::editor_choose_image(int layer_index) {
    JsonArray* arr = editor_layers();
    if (!arr || layer_index < 0 || static_cast<guint>(layer_index) >= json_array_get_length(arr)) return;
    JsonObject* layer = obj_of(json_array_get_element(arr, static_cast<guint>(layer_index)));
    if (!layer || jstr(layer, "type") != "image") return;
    std::string path = choose_file(window ? GTK_WINDOW(window) : nullptr, false, "Choose Image for Layer");
    if (path.empty()) return;
    if (editor_asset_dir.empty()) set_new_asset_dir(this);
    std::error_code ec;
    fs::create_directories(editor_asset_dir / "assets", ec);
    std::string id = jstr(layer, "id", "image");
    std::string fname = safe_asset_name(base_name(path));
    std::string rel = "assets/" + id + "-" + fname;
    int suffix = 2;
    while (fs::exists(editor_asset_dir / rel, ec)) rel = "assets/" + id + "-" + std::to_string(suffix++) + "-" + fname;
    fs::create_directories((editor_asset_dir / rel).parent_path(), ec);
    fs::copy_file(path, editor_asset_dir / rel, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        set_status("Could not copy image: " + ec.message(), -1);
        return;
    }
    j_set_string(layer, "src", rel);
    editor_assets[rel] = path;
    editor_build_props();
    editor_schedule_preview();
    set_status("Image layer updated", 1);
}

// ------------------------------------------------------------------ save
void App::editor_save() {
    if (!editor_scene.is_object()) return;
    editor_title = trim(editor_title);
    if (editor_title.empty()) editor_title = "Untitled Scene";
    if (ed_title_entry) gtk_entry_set_text(GTK_ENTRY(ed_title_entry), editor_title.c_str());
    JDoc assets = JDoc::object();
    for (const auto& [rel, path] : editor_assets) j_set_string(assets.obj(), rel.c_str(), path.string());
    const std::string scene_json = editor_scene.dump(false);
    const std::string title = editor_title, author = editor_author.empty() ? "You" : editor_author, desc = editor_desc;
    const std::string assets_json = assets.dump(false);
    const std::string settings_json = (editor_settings.is_array() && json_array_get_length(editor_settings.arr()) > 0)
                                          ? editor_settings.dump(false) : "";
    if (ed_status_label) gtk_label_set_text(GTK_LABEL(ed_status_label), "Saving scene...");
    auto finish = [this, title, author, desc, scene_json, assets_json, settings_json](const std::string& png) {
        std::string req = "{\"cmd\":\"save_scene\",\"title\":" + json_string_escape(title) +
                          ",\"author\":" + json_string_escape(author) + ",\"description\":" + json_string_escape(desc) +
                          ",\"scene_json\":" + json_string_escape(scene_json);
        if (!png.empty()) req += ",\"thumbnail_b64\":" + json_string_escape(base64_encode(png));
        if (assets_json != "{}" && !assets_json.empty()) req += ",\"assets\":" + assets_json;
        if (!settings_json.empty()) req += ",\"settings\":" + settings_json;
        req += "}";
        JDoc out;
        std::string err;
        if (!ui_ipc(req, &out, &err)) {
            if (ed_status_label) gtk_label_set_text(GTK_LABEL(ed_status_label), ("Save failed: " + err).c_str());
            set_status("Save scene failed: " + err, -1);
            return;
        }
        std::string new_id = jstr(jobj(out.obj(), "wallpaper"), "id");
        library.refresh();
        selected_id = new_id;
        library_rebuild_cards();
        if (!new_id.empty()) library_select(new_id, true);
        refresh_state(true);
        if (current_tab == "share") share_rebuild();
        std::string msg = "Saved \"" + title + "\" to library (" + new_id + ")";
        if (ed_status_label) gtk_label_set_text(GTK_LABEL(ed_status_label), msg.c_str());
        set_status(msg, 1);
    };
    if (ed_preview && ed_preview->loaded()) {
        ed_preview->take_snapshot_png([finish](const std::string& png) { finish(png); });
    } else {
        finish("");
    }
}

} // namespace lw::ui
