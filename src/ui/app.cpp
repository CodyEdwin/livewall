// GTK3 application shell: header, navigation, stack pages, polling and drag/drop.
#include "ui.h"

#include "core/paths.h"
#include "generated/assets.inc"

#include <gdk/gdk.h>
#include <gdk/gdkkeysyms.h>

#include <cstdlib>
#include <cstring>

namespace lw::ui {

namespace {

void on_window_destroy(GtkWidget* widget, gpointer data) {
    (void)widget;
    auto* app = static_cast<App*>(data);
    app->window = nullptr;
    gtk_main_quit();
}

void on_drop_received(GtkWidget* widget, GdkDragContext* ctx, gint x, gint y, GtkSelectionData* sel, guint info,
                      guint time, gpointer data) {
    (void)widget;
    (void)x;
    (void)y;
    (void)info;
    auto* app = static_cast<App*>(data);
    gchar** uris = gtk_selection_data_get_uris(sel);
    std::vector<std::string> paths;
    if (uris) {
        for (int i = 0; uris[i]; ++i) {
            gchar* filename = g_filename_from_uri(uris[i], nullptr, nullptr);
            if (filename) {
                paths.emplace_back(filename);
                g_free(filename);
            } else if (g_str_has_prefix(uris[i], "/")) {
                paths.emplace_back(uris[i]);
            }
        }
        g_strfreev(uris);
    }
    gtk_drag_finish(ctx, TRUE, FALSE, time);
    if (!paths.empty()) app->on_drop_uris(paths);
}

} // namespace

App::App() : state_doc(JDoc::object()), library(), editor_scene(JDoc::object()), editor_settings(JDoc::array()) {
    preview_hw = std::getenv("LIVEWALL_WEBKIT_SOFTWARE") == nullptr;
    refresh_state(false);
}

App::~App() {
    if (poll_source) {
        g_source_remove(poll_source);
        poll_source = 0;
    }
    if (ed_refresh_source) {
        g_source_remove(ed_refresh_source);
        ed_refresh_source = 0;
    }
    if (window) {
        if (preview) preview->shutdown();
        if (ed_preview) ed_preview->shutdown();
        g_signal_handlers_disconnect_by_data(window, this);
        gtk_widget_destroy(window);
        window = nullptr;
    }
    preview.reset();
    ed_preview.reset();
}

std::vector<MonitorInfo> App::monitors_from_state() const {
    std::vector<MonitorInfo> out;
    if (!state_doc.is_object()) return out;
    JsonNode* n = json_object_get_member(state_doc.obj(), "monitors");
    if (!n || !JSON_NODE_HOLDS_ARRAY(n)) return out;
    JsonArray* arr = json_node_get_array(n);
    for (guint i = 0; i < json_array_get_length(arr); ++i) {
        JsonNode* item = json_array_get_element(arr, i);
        if (!item || !JSON_NODE_HOLDS_OBJECT(item)) continue;
        JsonObject* o = json_node_get_object(item);
        MonitorInfo m;
        m.id = jstr(o, "id");
        m.name = jstr(o, "name", m.id);
        m.width = static_cast<int>(jint(o, "width", 0));
        m.height = static_cast<int>(jint(o, "height", 0));
        if (!m.id.empty()) out.push_back(m);
    }
    return out;
}

void App::build_window() {
    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "LiveWall - Live Desktop Wallpapers");
    gtk_window_set_default_size(GTK_WINDOW(window), 1180, 690);
    gtk_widget_set_size_request(window, 960, 600);
    add_class(window, "lw-main");
    gtk_window_set_default_icon_name("livewall");
    gtk_drag_dest_set(window, GTK_DEST_DEFAULT_ALL, nullptr, 0, GDK_ACTION_COPY);
    gtk_drag_dest_add_uri_targets(window);
    g_signal_connect(window, "destroy", G_CALLBACK(on_window_destroy), this);
    g_signal_connect(window, "delete-event", G_CALLBACK(+[](GtkWidget*, GdkEvent*, gpointer data) -> gboolean {
        auto* app = static_cast<App*>(data);
        if (app->preview) app->preview->shutdown();
        if (app->ed_preview) app->ed_preview->shutdown();
        return FALSE;
    }), this);
    g_signal_connect(window, "drag-data-received", G_CALLBACK(on_drop_received), this);

    GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(window), root);

    // ---- header
    GtkWidget* header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    add_class(header, "topbar");
    gtk_box_pack_start(GTK_BOX(root), header, FALSE, FALSE, 0);

    GtkWidget* brand = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* logo = gtk_label_new(nullptr);
    gtk_label_set_markup(GTK_LABEL(logo), "<span foreground=\"#8b7cff\">LIVE</span><span foreground=\"#ffffff\">WALL</span>");
    gtk_label_set_xalign(GTK_LABEL(logo), 0.0f);
    add_class(logo, "logo");
    gtk_box_pack_start(GTK_BOX(brand), logo, FALSE, FALSE, 0);
    GtkWidget* subtitle = mk_label("Live desktop wallpapers", "subtitle");
    gtk_box_pack_start(GTK_BOX(brand), subtitle, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(header), brand, FALSE, FALSE, 0);

    GtkWidget* nav = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_halign(nav, GTK_ALIGN_CENTER);
    gtk_widget_set_hexpand(nav, TRUE);
    gtk_box_set_center_widget(GTK_BOX(header), nav);
    const std::vector<std::pair<std::string, std::string>> tabs = {
        {"library", "Installed"}, {"playlists", "Playlists"}, {"editor", "Editor"}, {"share", "Share & Import"}, {"settings", "Settings"}};
    for (const auto& [id, label] : tabs) {
        GtkWidget* b = mk_button(label, "nav-button");
        connect_simple(G_OBJECT(b), "clicked", [this, id]() { switch_tab(id); });
        gtk_box_pack_start(GTK_BOX(nav), b, FALSE, FALSE, 0);
        nav_buttons.emplace_back(id, b);
    }

    GtkWidget* right = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    now_playing_label = mk_label("Engine offline", "now-playing");
    gtk_label_set_ellipsize(GTK_LABEL(now_playing_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(now_playing_label), 34);
    gtk_box_pack_start(GTK_BOX(right), now_playing_label, FALSE, FALSE, 0);
    pause_button = mk_button("Pause", "secondary-button");
    add_class(pause_button, "small-button");
    connect_simple(G_OBJECT(pause_button), "clicked", [this]() { toggle_pause(); });
    gtk_box_pack_start(GTK_BOX(right), pause_button, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(header), right, FALSE, FALSE, 0);

    // ---- pages
    stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(stack), 120);
    gtk_widget_set_hexpand(stack, TRUE);
    gtk_widget_set_vexpand(stack, TRUE);
    gtk_box_pack_start(GTK_BOX(root), stack, TRUE, TRUE, 0);
    gtk_stack_add_named(GTK_STACK(stack), build_library_page(), "library");
    gtk_stack_add_named(GTK_STACK(stack), build_playlists_page(), "playlists");
    gtk_stack_add_named(GTK_STACK(stack), build_editor_page(), "editor");
    gtk_stack_add_named(GTK_STACK(stack), build_share_page(), "share");
    gtk_stack_add_named(GTK_STACK(stack), build_settings_page(), "settings");

    // ---- status bar
    status_label = mk_label("Ready", "statusbar");
    gtk_widget_set_hexpand(status_label, TRUE);
    gtk_box_pack_end(GTK_BOX(root), status_label, FALSE, FALSE, 0);

    gtk_widget_show_all(window);
    update_header();
    poll_source = g_timeout_add(800, [](gpointer data) -> gboolean {
        static_cast<App*>(data)->on_poll();
        return G_SOURCE_CONTINUE;
    }, this);
}

void App::set_status(const std::string& msg, int kind) {
    if (!status_label) return;
    gtk_label_set_text(GTK_LABEL(status_label), msg.c_str());
    remove_class(status_label, "toast-ok");
    remove_class(status_label, "toast-error");
    remove_class(status_label, "toast-idle");
    if (kind > 0) add_class(status_label, "toast-ok");
    else if (kind < 0) add_class(status_label, "toast-error");
    else add_class(status_label, "toast-idle");
}

void App::switch_tab(const std::string& tab) {
    if (!stack) return;
    if (!gtk_stack_get_child_by_name(GTK_STACK(stack), tab.c_str())) return;
    // Tear down hidden WebKit previews: each live preview has a full web page
    // renderer behind it, so keeping inactive tabs loaded doubles UI memory.
    if (current_tab == "library" && tab != "library" && preview) preview->shutdown();
    if (current_tab == "editor" && tab != "editor" && ed_preview) ed_preview->shutdown();
    current_tab = tab;
    gtk_stack_set_visible_child_name(GTK_STACK(stack), tab.c_str());
    for (auto& [id, btn] : nav_buttons) set_class(btn, "active", id == tab);
    if (tab == "library") {
        if (!selected_id.empty()) library_update_detail();
    } else if (tab == "playlists") {
        playlists_reload();
    } else if (tab == "share") {
        share_rebuild();
    } else if (tab == "settings") {
        settings_load_controls();
    } else if (tab == "editor") {
        editor_ensure_initialized();
        editor_refresh_preview_now();
    }
}

void App::update_header() {
    if (!now_playing_label) return;
    if (!have_state) {
        gtk_label_set_text(GTK_LABEL(now_playing_label), "Engine offline");
        gtk_button_set_label(GTK_BUTTON(pause_button), "Pause");
        gtk_widget_set_sensitive(pause_button, FALSE);
        return;
    }
    gtk_widget_set_sensitive(pause_button, TRUE);
    bool user_paused = jbool(state_doc.obj(), "user_paused", false);
    gtk_button_set_label(GTK_BUTTON(pause_button), user_paused ? "Resume" : "Pause");
    std::string title, mon;
    JsonObject* cur = jobj(state_doc.obj(), "current");
    std::string primary = primary_monitor_id();
    if (cur && !primary.empty()) {
        JsonObject* c = jobj(cur, primary.c_str());
        if (c) {
            title = jstr(c, "title");
            mon = primary;
        }
    }
    std::string text = title.empty() ? "No wallpaper playing" : ("Now playing: " + title + "  \xC2\xB7  " + mon);
    if (jbool(state_doc.obj(), "user_paused", false)) text += "  (paused)";
    if (jbool(state_doc.obj(), "screensaver_active", false)) text = "Screensaver active";
    gtk_label_set_text(GTK_LABEL(now_playing_label), text.c_str());
}

std::string App::primary_monitor_id() const {
    // Read the primary flag from the cached status JSON.
    if (!state_doc.is_object()) return "";
    JsonNode* n = json_object_get_member(state_doc.obj(), "monitors");
    if (n && JSON_NODE_HOLDS_ARRAY(n)) {
        JsonArray* arr = json_node_get_array(n);
        std::string first;
        for (guint i = 0; i < json_array_get_length(arr); ++i) {
            JsonNode* item = json_array_get_element(arr, i);
            if (!item || !JSON_NODE_HOLDS_OBJECT(item)) continue;
            JsonObject* o = json_node_get_object(item);
            std::string id = jstr(o, "id");
            if (first.empty()) first = id;
            if (jbool(o, "primary", false)) return id;
        }
        return first;
    }
    return "";
}

void App::refresh_state(bool update_views) {
    JDoc doc;
    std::string err;
    if (!ui_ipc("{\"cmd\":\"status\"}", &doc, &err)) {
        bool was_have = have_state;
        have_state = false;
        state_doc = JDoc::object();
        update_header();
        if (update_views) set_status("Engine unavailable: " + err, -1);
        (void)was_have;
        return;
    }
    state_doc = std::move(doc);
    have_state = true;
    update_header();
    if (update_views) {
        if (monitor_combo) library_fill_monitor_combo(monitor_combo, true);
        if (current_tab == "share") share_rebuild();
        if (current_tab == "playlists" && !editing_new) playlists_rebuild_list();
        if (current_tab == "settings") settings_load_controls();
    }
}

void App::on_poll() {
    refresh_state(false);
}

void App::toggle_pause() {
    if (!have_state) return;
    bool user_paused = jbool(state_doc.obj(), "user_paused", false);
    JDoc out;
    std::string err;
    bool ok = ui_ipc(user_paused ? "{\"cmd\":\"resume\"}" : "{\"cmd\":\"pause\"}", &out, &err);
    if (!ok) set_status("Pause failed: " + err, -1);
    else set_status(user_paused ? "Wallpapers resumed" : "Wallpapers paused", 1);
    refresh_state(false);
    if (preview && selected_id.size()) {
        // keep the preview independent of global pause
    }
}

void App::on_drop_uris(const std::vector<std::string>& uris) {
    int ok = 0, failed = 0;
    std::string last_id, last_err;
    for (const auto& p : uris) {
        JDoc out;
        std::string err;
        std::string req = "{\"cmd\":\"import\",\"path\":" + json_string_escape(p) + "}";
        if (ui_ipc(req, &out, &err)) {
            ++ok;
            last_id = jstr(jobj(out.obj(), "wallpaper"), "id");
        } else {
            ++failed;
            last_err = err;
        }
    }
    library.refresh();
    library_rebuild_cards();
    if (!last_id.empty()) library_select(last_id, true);
    if (current_tab == "share") share_rebuild();
    if (failed == 0)
        set_status("Imported " + std::to_string(ok) + " wallpaper" + (ok == 1 ? "" : "s"), 1);
    else
        set_status("Imported " + std::to_string(ok) + ", failed " + std::to_string(failed) + ": " + last_err, -1);
}

struct UiShot {
    App* app;
    std::string path;
};

static gboolean ui_autoclose_cb(gpointer data) {
    auto* shot = static_cast<UiShot*>(data);
    if (!shot->path.empty()) {
        GdkWindow* root = gdk_get_default_root_window();
        if (root) {
            int w = gdk_window_get_width(root), h = gdk_window_get_height(root);
            GdkPixbuf* pb = gdk_pixbuf_get_from_window(root, 0, 0, w, h);
            if (pb) {
                GError* err = nullptr;
                gdk_pixbuf_save(pb, shot->path.c_str(), "png", &err, nullptr);
                if (err) g_error_free(err);
                g_object_unref(pb);
            }
        }
    }
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

static void ui_shot_free(gpointer data) { delete static_cast<UiShot*>(data); }

int run_ui() {
    int argc = 0;
    char** argv = nullptr;
    gtk_init(&argc, &argv);
    GtkSettings* gs = gtk_settings_get_default();
    if (gs) g_object_set(gs, "gtk-application-prefer-dark-theme", TRUE, nullptr);
    GtkCssProvider* provider = gtk_css_provider_new();
    GError* err = nullptr;
    gtk_css_provider_load_from_data(provider, kStyleCss, -1, &err);
    if (err) {
        std::fprintf(stderr, "livewall ui: CSS error: %s\n", err->message);
        g_error_free(err);
    }
    GdkScreen* screen = gdk_screen_get_default();
    if (screen) gtk_style_context_add_provider_for_screen(screen, GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);

    App app;
    app.build_window();
    const char* tab = std::getenv("LIVEWALL_UI_TAB");
    app.switch_tab(tab && *tab ? tab : "library");
    // Automation hooks used by the UI integration tests (same code paths as the UI actions).
    if (const char* spec = std::getenv("LIVEWALL_UI_EXPORT_SPEC")) {
        std::string s = spec;
        auto eq = s.find('=');
        if (eq != std::string::npos) app.export_wallpaper_to(s.substr(0, eq), s.substr(eq + 1));
    }
    if (const char* imp = std::getenv("LIVEWALL_UI_IMPORT_PATH")) {
        if (*imp) app.on_drop_uris({std::string(imp)});
    }
    const char* shot = std::getenv("LIVEWALL_UI_SHOT");
    const char* close_ms = std::getenv("LIVEWALL_UI_AUTOCLOSE_MS");
    if (shot || close_ms) {
        int ms = close_ms ? std::atoi(close_ms) : 2500;
        if (ms < 100) ms = 100;
        auto* info = new UiShot{&app, shot ? shot : ""};
        g_timeout_add_full(G_PRIORITY_DEFAULT, static_cast<guint>(ms), ui_autoclose_cb, info, ui_shot_free);
    }
    gtk_main();
    return 0;
}

} // namespace lw::ui
