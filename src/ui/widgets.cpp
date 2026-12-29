#include "ui.h"

#include "core/ipc.h"
#include "core/paths.h"
#include "core/util.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace lw::ui {

GtkWidget* mk_label(const std::string& text, const char* css_class) {
    GtkWidget* l = gtk_label_new(text.c_str());
    gtk_label_set_xalign(GTK_LABEL(l), 0.0f);
    if (css_class) add_class(l, css_class);
    return l;
}

GtkWidget* mk_button(const std::string& text, const char* css_class) {
    GtkWidget* b = gtk_button_new_with_label(text.c_str());
    if (css_class) add_class(b, css_class);
    return b;
}

GtkWidget* mk_scrolled(GtkWidget* child, bool horizontal) {
    GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), horizontal ? GTK_POLICY_AUTOMATIC : GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sw), child);
    gtk_widget_set_hexpand(sw, TRUE);
    gtk_widget_set_vexpand(sw, TRUE);
    return sw;
}

GtkWidget* mk_spin(double value, double min, double max, double step, int digits) {
    GtkWidget* s = gtk_spin_button_new_with_range(min, max, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), digits);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(s), TRUE);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), value);
    gtk_entry_set_width_chars(GTK_ENTRY(s), 6);
    return s;
}

void add_class(GtkWidget* w, const char* cls) {
    if (!w || !cls) return;
    gtk_style_context_add_class(gtk_widget_get_style_context(w), cls);
}

void remove_class(GtkWidget* w, const char* cls) {
    if (!w || !cls) return;
    gtk_style_context_remove_class(gtk_widget_get_style_context(w), cls);
}

void set_class(GtkWidget* w, const char* cls, bool enabled) {
    if (enabled) add_class(w, cls);
    else remove_class(w, cls);
}

void apply_tooltip(GtkWidget* w, const char* tip) {
    if (w && tip) gtk_widget_set_tooltip_text(w, tip);
}

bool ui_ipc(const std::string& request, JDoc* out_doc, std::string* err) {
    std::string reply, e;
    if (!ipc::request(paths::socket_path(), request, reply, e, 20000)) {
        if (err) *err = e;
        return false;
    }
    try {
        JDoc doc = JDoc::parse(reply, "engine reply");
        bool ok = jbool(doc.obj(), "ok", false);
        if (!ok && err) *err = jstr(doc.obj(), "error", "request failed");
        if (out_doc) *out_doc = std::move(doc);
        return ok;
    } catch (const std::exception& exc) {
        if (err) *err = exc.what();
        return false;
    }
}

static std::map<std::string, SettingValue> settings_from_object(JsonObject* obj) {
    std::map<std::string, SettingValue> out;
    if (!obj) return out;
    GList* members = json_object_get_members(obj);
    for (GList* l = members; l; l = l->next) {
        const char* k = static_cast<const char*>(l->data);
        auto v = setting_value_from_node(json_object_get_member(obj, k));
        if (v) out[k] = *v;
    }
    g_list_free(members);
    return out;
}

std::map<std::string, SettingValue> state_wallpaper_settings(const App& app, const std::string& wid) {
    if (!app.state_doc.is_object()) return {};
    JsonObject* ws = jobj(app.state_doc.obj(), "wallpaper_settings");
    if (!ws) return {};
    return settings_from_object(jobj(ws, wid.c_str()));
}

Settings state_settings(const App& app) {
    if (!app.state_doc.is_object()) return default_settings();
    return normalize_settings(jobj(app.state_doc.obj(), "settings"));
}

std::map<std::string, SettingDef> state_setting_defs(const App& app, const std::string& wid) {
    std::map<std::string, SettingDef> out;
    const Wallpaper* w = app.library.get(wid);
    if (!w) return out;
    for (const auto& d : w->project.settings) out[d.key] = d;
    return out;
}

bool hex_to_rgba(const std::string& hex, GdkRGBA& out) {
    if (hex.size() != 7 && hex.size() != 9) return false;
    if (hex[0] != '#') return false;
    auto byte = [&](std::size_t pos) -> int {
        char buf[3] = {hex[pos], hex[pos + 1], 0};
        char* end = nullptr;
        long v = std::strtol(buf, &end, 16);
        return (end && *end == '\0') ? static_cast<int>(v) : -1;
    };
    int r = byte(1), g = byte(3), b = byte(5);
    if (r < 0 || g < 0 || b < 0) return false;
    int a = hex.size() == 9 ? byte(7) : 255;
    if (a < 0) a = 255;
    out.red = r / 255.0;
    out.green = g / 255.0;
    out.blue = b / 255.0;
    out.alpha = a / 255.0;
    return true;
}

std::string rgba_to_hex(const GdkRGBA& c, bool with_alpha) {
    auto byte = [](double v) -> int {
        int i = static_cast<int>(v * 255.0 + 0.5);
        return i < 0 ? 0 : (i > 255 ? 255 : i);
    };
    char buf[16];
    if (with_alpha)
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x%02x", byte(c.red), byte(c.green), byte(c.blue), byte(c.alpha));
    else
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", byte(c.red), byte(c.green), byte(c.blue));
    return buf;
}

std::string exe_path() {
    char buf[4096];
    ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return "";
    buf[n] = '\0';
    return buf;
}

bool write_autostart(bool enabled) {
    fs::path file = paths::autostart_file();
    std::error_code ec;
    if (!enabled) {
        fs::remove(file, ec);
        return true;
    }
    fs::create_directories(file.parent_path(), ec);
    std::string exe = exe_path();
    std::string content =
        "[Desktop Entry]\nType=Application\nName=LiveWall Engine\nComment=Live desktop wallpapers\nExec=\"" + exe +
        "\" _daemon\nIcon=livewall\nTerminal=false\nX-GNOME-Autostart-enabled=true\n";
    if (!write_file_atomic(file, content)) return false;
    ::chmod(file.c_str(), 0644);
    return true;
}

std::string choose_file(GtkWindow* parent, bool save, const std::string& title, const std::string& suggested) {
    GtkWidget* dlg = gtk_file_chooser_dialog_new(
        title.c_str(), parent, save ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN, "_Cancel",
        GTK_RESPONSE_CANCEL, save ? "_Save" : "_Open", GTK_RESPONSE_ACCEPT, nullptr);
    if (save) {
        gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
        if (!suggested.empty()) gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), suggested.c_str());
    }
    std::string out;
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        gchar* f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (f) {
            out = f;
            g_free(f);
        }
    }
    gtk_widget_destroy(dlg);
    return out;
}

std::string choose_folder(GtkWindow* parent, const std::string& title) {
    GtkWidget* dlg = gtk_file_chooser_dialog_new(title.c_str(), parent, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
                                                 "_Cancel", GTK_RESPONSE_CANCEL, "_Select", GTK_RESPONSE_ACCEPT,
                                                 nullptr);
    std::string out;
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        gchar* f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (f) {
            out = f;
            g_free(f);
        }
    }
    gtk_widget_destroy(dlg);
    return out;
}

GtkWidget* make_color_button(const std::string& hex, bool alpha) {
    GtkWidget* b = gtk_color_button_new();
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(b), alpha ? TRUE : FALSE);
    color_button_set(b, hex);
    return b;
}

void color_button_set(GtkWidget* button, const std::string& hex) {
    GdkRGBA c{1, 1, 1, 1};
    hex_to_rgba(hex, c);
    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(button), &c);
}

std::string color_button_get(GtkWidget* button, bool alpha) {
    GdkRGBA c{0, 0, 0, 1};
    gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(button), &c);
    return rgba_to_hex(c, alpha);
}

std::string setting_value_to_string(const SettingValue& v) {
    if (std::holds_alternative<std::string>(v)) return std::get<std::string>(v);
    if (std::holds_alternative<bool>(v)) return std::get<bool>(v) ? "1" : "0";
    double d = std::get<double>(v);
    char buf[64];
    if (d == static_cast<double>(static_cast<long long>(d))) std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(d));
    else std::snprintf(buf, sizeof(buf), "%.4g", d);
    return buf;
}

SettingValue parse_setting_value(const std::string& raw) {
    std::string v = to_lower(trim(raw));
    if (v == "true" || v == "yes" || v == "on") return true;
    if (v == "false" || v == "no" || v == "off") return false;
    char* end = nullptr;
    double d = std::strtod(raw.c_str(), &end);
    if (end && *end == '\0' && end != raw.c_str() && std::isfinite(d)) return d;
    return raw;
}

std::string base_name(const std::string& path) {
    try {
        return fs::path(path).filename().string();
    } catch (...) {
        return path;
    }
}

static void simple_bridge(GObject* obj, gpointer data) {
    (void)obj;
    auto* fn = static_cast<std::function<void()>*>(data);
    if (fn && *fn) (*fn)();
}

static void simple_destroy(gpointer data, GClosure* closure) {
    (void)closure;
    delete static_cast<std::function<void()>*>(data);
}

void connect_simple(GObject* obj, const char* signal, std::function<void()> fn) {
    g_signal_connect_data(obj, signal, G_CALLBACK(simple_bridge), new std::function<void()>(std::move(fn)),
                          simple_destroy, static_cast<GConnectFlags>(0));
}

static gboolean switch_bridge(GObject* obj, GParamSpec* pspec, gpointer data) {
    (void)pspec;
    auto* fn = static_cast<std::function<void(bool)>*>(data);
    if (fn && *fn) (*fn)(gtk_switch_get_active(GTK_SWITCH(obj)) ? true : false);
    return FALSE;
}

static void switch_destroy(gpointer data, GClosure* closure) {
    (void)closure;
    delete static_cast<std::function<void(bool)>*>(data);
}

void connect_switch(GtkWidget* sw, std::function<void(bool)> fn) {
    g_signal_connect_data(sw, "notify::active", G_CALLBACK(switch_bridge), new std::function<void(bool)>(std::move(fn)),
                          switch_destroy, static_cast<GConnectFlags>(0));
}

} // namespace lw::ui
