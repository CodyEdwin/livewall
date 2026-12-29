#include "desktop_icons.h"

#include "core/json_util.h"
#include "core/paths.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gdk/gdk.h>
#include <gio/gio.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <fstream>
#include <sstream>

namespace lw::engine {

namespace {

constexpr std::size_t kMaxEntries = 200;
constexpr int kIconSize = 64;

std::string home_dir_str() {
    const char* h = std::getenv("HOME");
    return h && *h ? std::string(h) : std::string("/tmp");
}

std::string expand_xdg_path(std::string value) {
    // user-dirs.dirs values look like "$HOME/Desktop" (quoted, already unquoted here).
    const std::string home = home_dir_str();
    if (value == "$HOME" || value == "${HOME}") return home;
    if (starts_with(value, "$HOME/")) return home + value.substr(5);
    if (starts_with(value, "${HOME}/")) return home + value.substr(7);
    return value;
}

fs::path parse_user_dirs_desktop() {
    fs::path cfg;
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) cfg = fs::path(xdg) / "user-dirs.dirs";
    else cfg = fs::path(home_dir_str()) / ".config" / "user-dirs.dirs";
    std::ifstream in(cfg);
    if (!in) return {};
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (!starts_with(t, "XDG_DESKTOP_DIR=")) continue;
        std::string v = trim(t.substr(std::strlen("XDG_DESKTOP_DIR=")));
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        v = expand_xdg_path(v);
        if (!v.empty() && v[0] == '/') return fs::path(v);
        return {};
    }
    return {};
}

std::string run_xdg_user_dir() {
    gchar* out = nullptr;
    gint status = 0;
    GError* err = nullptr;
    gchar* argv[] = {const_cast<gchar*>("xdg-user-dir"), const_cast<gchar*>("DESKTOP"), nullptr};
    gboolean ok = g_spawn_sync(nullptr, argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, &out, nullptr, &status,
                               &err);
    std::string result;
    if (err) g_error_free(err);
    if (ok && g_spawn_check_wait_status(status, nullptr) && out) {
        result = trim(out);
    }
    g_free(out);
    if (!result.empty() && result[0] == '/') return result;
    return {};
}

std::string type_from_name(const std::string& name) {
    gchar* ct = g_content_type_guess(name.c_str(), nullptr, 0, nullptr);
    std::string out = ct ? ct : "application/octet-stream";
    g_free(ct);
    return out;
}

std::string desktop_file_icon_value(const fs::path& path) {
    std::ifstream in(path);
    if (!in) return {};
    std::string line;
    bool in_entry = false;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        if (t.front() == '[' && t.back() == ']') {
            in_entry = (t == "[Desktop Entry]");
            continue;
        }
        if (!in_entry) continue;
        if (starts_with(t, "Icon=")) return trim(t.substr(5));
    }
    return {};
}

std::string cached_path_for(const std::string& prefix, const std::string& key) {
    std::error_code ec;
    fs::path dir = paths::cache_dir() / "desktop-icons";
    fs::create_directories(dir, ec);
    guint h = g_str_hash(key.c_str());
    return (dir / (prefix + "-" + std::to_string(h) + ".png")).string();
}

std::string save_pixbuf_cache(GdkPixbuf* pb, const std::string& prefix, const std::string& key) {
    std::string dest = cached_path_for(prefix, key);
    std::error_code ec;
    if (fs::is_regular_file(dest, ec)) return dest;
    std::string tmp = dest + "." + random_hex(4) + ".tmp";
    GError* err = nullptr;
    gboolean ok = gdk_pixbuf_save(pb, tmp.c_str(), "png", &err, nullptr);
    if (err) g_error_free(err);
    if (!ok) {
        fs::remove(tmp, ec);
        return {};
    }
    fs::rename(tmp, dest, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return {};
    }
    return dest;
}

GdkPixbuf* load_or_make_fallback_icon(const std::string& kind) {
    std::string dest = cached_path_for("fallback", kind);
    std::error_code ec;
    if (fs::is_regular_file(dest, ec)) {
        GError* err = nullptr;
        GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(dest.c_str(), kIconSize, kIconSize, TRUE, &err);
        if (err) g_error_free(err);
        if (pb) return pb;
    }

    const int S = kIconSize;
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, S, S);
    cairo_t* cr = cairo_create(surf);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    auto round_rect = [&](double x, double y, double w, double h, double r) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
        cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
        cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
        cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
        cairo_close_path(cr);
    };
    if (kind == "folder") {
        cairo_set_source_rgb(cr, 0.85, 0.62, 0.16);
        round_rect(5, 20, 54, 34, 5);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.96, 0.76, 0.28);
        round_rect(5, 14, 28, 16, 4);
        cairo_fill(cr);
        round_rect(5, 22, 54, 31, 5);
        cairo_fill(cr);
    } else if (kind == "home") {
        cairo_set_source_rgb(cr, 0.92, 0.50, 0.18);
        cairo_move_to(cr, 32, 8);
        cairo_line_to(cr, 58, 30);
        cairo_line_to(cr, 50, 30);
        cairo_line_to(cr, 50, 56);
        cairo_line_to(cr, 14, 56);
        cairo_line_to(cr, 14, 30);
        cairo_line_to(cr, 6, 30);
        cairo_close_path(cr);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.30, 0.16, 0.08);
        round_rect(26, 36, 12, 20, 2);
        cairo_fill(cr);
    } else if (kind == "trash") {
        cairo_set_source_rgb(cr, 0.72, 0.75, 0.80);
        round_rect(13, 18, 38, 42, 4);
        cairo_fill(cr);
        round_rect(9, 12, 46, 7, 3);
        cairo_fill(cr);
        round_rect(25, 7, 14, 6, 3);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.42, 0.46, 0.52);
        for (int i = 0; i < 3; ++i) round_rect(22 + i * 8, 27, 3, 24, 1.5), cairo_fill(cr);
    } else if (kind == "app") {
        cairo_set_source_rgb(cr, 0.16, 0.44, 0.85);
        round_rect(7, 12, 50, 40, 6);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.84, 0.91, 1.0);
        cairo_arc(cr, 32, 33, 11, 0, 2 * M_PI);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.16, 0.44, 0.85);
        cairo_move_to(cr, 29, 26);
        cairo_line_to(cr, 39, 33);
        cairo_line_to(cr, 29, 40);
        cairo_close_path(cr);
        cairo_fill(cr);
    } else {
        cairo_set_source_rgb(cr, 0.93, 0.94, 0.96);
        round_rect(12, 7, 40, 50, 4);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.68, 0.72, 0.78);
        cairo_set_line_width(cr, 2.0);
        round_rect(12, 7, 40, 50, 4);
        cairo_stroke(cr);
        cairo_move_to(cr, 40, 7);
        cairo_line_to(cr, 52, 19);
        cairo_line_to(cr, 40, 19);
        cairo_close_path(cr);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.55, 0.60, 0.68);
        for (int i = 0; i < 4; ++i) round_rect(19, 26 + i * 7, 26 - i * 3, 3, 1.5), cairo_fill(cr);
    }
    cairo_destroy(cr);

    std::string tmp = dest + "." + random_hex(4) + ".tmp";
    cairo_status_t st = cairo_surface_write_to_png(surf, tmp.c_str());
    cairo_surface_destroy(surf);
    if (st != CAIRO_STATUS_SUCCESS) {
        fs::remove(tmp, ec);
        return nullptr;
    }
    fs::rename(tmp, dest, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return nullptr;
    }
    GError* err = nullptr;
    GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(dest.c_str(), kIconSize, kIconSize, TRUE, &err);
    if (err) g_error_free(err);
    return pb;
}

GdkPixbuf* load_themed_icon(const std::vector<std::string>& names, int size) {
    if (!gdk_display_get_default()) return nullptr;
    GtkIconTheme* theme = gtk_icon_theme_get_default();
    if (!theme) return nullptr;
    for (const auto& n : names) {
        if (n.empty()) continue;
        GtkIconInfo* info = gtk_icon_theme_lookup_icon(theme, n.c_str(), size, GTK_ICON_LOOKUP_FORCE_SIZE);
        if (!info) continue;
        GError* err = nullptr;
        GdkPixbuf* pb = gtk_icon_info_load_icon(info, &err);
        g_object_unref(info);
        if (err) g_error_free(err);
        if (pb) {
            if (gdk_pixbuf_get_width(pb) != size || gdk_pixbuf_get_height(pb) != size) {
                GdkPixbuf* scaled = gdk_pixbuf_scale_simple(pb, size, size, GDK_INTERP_BILINEAR);
                g_object_unref(pb);
                if (scaled) pb = scaled;
            }
            return pb;
        }
    }
    return nullptr;
}

bool window_prop_mapped(Display* dpy, Window win) {
    if (!win) return false;
    XWindowAttributes attr;
    if (!XGetWindowAttributes(dpy, win, &attr)) return false;
    return attr.map_state == IsViewable;
}

struct WorkAreaRect {
    long x = 0, y = 0, w = 0, h = 0;
    bool valid = false;
};

WorkAreaRect read_workarea() {
    WorkAreaRect out;
    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) return out;
    Atom atom = XInternAtom(dpy, "_NET_WORKAREA", True);
    Atom cardinal = XInternAtom(dpy, "CARDINAL", True);
    if (atom == None || cardinal == None) {
        XCloseDisplay(dpy);
        return out;
    }
    Atom actual = None;
    int format = 0;
    unsigned long nitems = 0, after = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(dpy, DefaultRootWindow(dpy), atom, 0, 4, False, cardinal, &actual, &format, &nitems,
                           &after, &data) == Success &&
        data) {
        if (format == 32 && nitems >= 4) {
            unsigned long vals[4] = {0, 0, 0, 0};
            std::memcpy(vals, data, sizeof(unsigned long) * 4);
            out.x = static_cast<long>(vals[0]);
            out.y = static_cast<long>(vals[1]);
            out.w = static_cast<long>(vals[2]);
            out.h = static_cast<long>(vals[3]);
            out.valid = out.w > 0 && out.h > 0;
        }
        XFree(data);
    }
    XCloseDisplay(dpy);
    return out;
}

Window xfdesktop_window() {
    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) return 0;
    Atom atom = XInternAtom(dpy, "XFCE_DESKTOP_WINDOW", True);
    if (atom == None) {
        XCloseDisplay(dpy);
        return 0;
    }
    Atom actual = None;
    int format = 0;
    unsigned long nitems = 0, after = 0;
    unsigned char* data = nullptr;
    Window result = 0;
    if (XGetWindowProperty(dpy, DefaultRootWindow(dpy), atom, 0, 1, False, XA_WINDOW, &actual, &format, &nitems,
                           &after, &data) == Success &&
        data) {
        if (format == 32 && nitems >= 1) {
            unsigned long v = 0;
            std::memcpy(&v, data, sizeof(unsigned long));
            result = static_cast<Window>(v);
        }
        XFree(data);
    }
    if (result && !window_prop_mapped(dpy, result)) result = 0;
    XCloseDisplay(dpy);
    return result;
}

} // namespace

fs::path DesktopIcons::resolve_desktop_dir() {
    const char* direct = std::getenv("LIVEWALL_DESKTOP_DIR");
    if (direct && *direct) return fs::path(direct);
    const char* env = std::getenv("XDG_DESKTOP_DIR");
    if (env && *env && env[0] == '/') return fs::path(env);
    fs::path from_cfg = parse_user_dirs_desktop();
    if (!from_cfg.empty()) return from_cfg;
    std::error_code ec;
    std::string xdg = run_xdg_user_dir();
    if (!xdg.empty() && xdg != home_dir_str()) return fs::path(xdg);
    fs::path fallback = fs::path(home_dir_str()) / "Desktop";
    (void)ec;
    return fallback;
}

DesktopIcons::DesktopIcons(const fs::path& desktop_dir) {
    dir_ = desktop_dir.empty() ? resolve_desktop_dir() : desktop_dir;
    if (!dir_.is_absolute()) {
        std::error_code ec;
        fs::path abs = fs::absolute(dir_, ec);
        if (!ec) dir_ = abs;
    }
    dir_ = dir_.lexically_normal();
    refresh();
}

DesktopIcons::~DesktopIcons() {
    stop_monitor();
}

bool DesktopIcons::is_hidden_name(const std::string& name) {
    return name.empty() || name[0] == '.';
}

bool DesktopIcons::is_valid_entry_name(const std::string& name) {
    if (name.empty() || name.size() > 255) return false;
    if (name == "." || name == "..") return false;
    if (name.find('/') != std::string::npos) return false;
    if (name.find('\0') != std::string::npos) return false;
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7f) return false;
    }
    return true;
}

std::string DesktopIcons::url_encode_path(const std::string& path) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(path.size() + 8);
    for (unsigned char c : path) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '/' || c == '-' ||
            c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0xF]);
        }
    }
    return out;
}

std::string DesktopIcons::unique_name(const fs::path& dir, const std::string& desired, bool is_dir,
                                      bool preserve_extension) {
    std::string base = desired.empty() ? (is_dir ? "New Folder" : "file") : desired;
    std::error_code ec;
    auto exists = [&](const std::string& n) {
        fs::path p = dir / n;
        return fs::exists(p, ec) || fs::is_symlink(fs::symlink_status(p, ec));
    };
    if (!exists(base)) return base;
    std::string stem = base, ext;
    if (!is_dir && preserve_extension) {
        std::size_t dot = base.rfind('.');
        if (dot != std::string::npos && dot > 0) {
            stem = base.substr(0, dot);
            ext = base.substr(dot);
        }
    }
    for (int n = 2; n < 10000; ++n) {
        std::string cand = stem + " (" + std::to_string(n) + ")" + ext;
        if (!exists(cand)) return cand;
    }
    for (int tries = 0; tries < 100; ++tries) {
        std::string cand = stem + " (" + random_hex(3) + ")" + ext;
        if (!exists(cand)) return cand;
    }
    return stem + " (" + random_hex(6) + ")" + ext;
}

std::string DesktopIcons::icon_uri_for(const fs::path& path, const std::string& name, const std::string& kind) {
    std::string eff_kind = kind;
    if (eff_kind == "special") {
        std::string low = to_lower(name);
        if (low.find("trash") != std::string::npos) eff_kind = "trash";
        else if (low.find("home") != std::string::npos) eff_kind = "home";
        else eff_kind = "file";
    }

    // A .desktop file may point at an absolute icon file.
    if (eff_kind == "app" && !path.empty()) {
        std::string custom = desktop_file_icon_value(path);
        if (!custom.empty() && custom[0] == '/') {
            std::error_code ec;
            if (fs::is_regular_file(custom, ec)) return "file://" + url_encode_path(custom);
        }
    }

    std::string name_for_type = name.empty() && !path.empty() ? path.filename().string() : name;
    std::string app_custom;
    if (eff_kind == "app" && !path.empty()) app_custom = desktop_file_icon_value(path);
    std::string key;
    if (eff_kind == "file") key = "file:" + type_from_name(name_for_type);
    else if (eff_kind == "app") key = "app:" + (app_custom.empty() ? std::string("application-x-desktop") : app_custom);
    else key = eff_kind;
    std::string cached = cached_path_for("theme", key);
    std::error_code ec;
    if (fs::is_regular_file(cached, ec)) return "file://" + url_encode_path(cached);

    GdkPixbuf* pb = nullptr;
    std::vector<std::string> themed_names;
    if (eff_kind == "home") {
        themed_names = {"user-home", "go-home", "folder-home"};
    } else if (eff_kind == "trash") {
        themed_names = {"user-trash", "user-trash-full", "trash"};
    } else if (eff_kind == "folder") {
        themed_names = {"folder", "inode-directory"};
    } else if (eff_kind == "app") {
        if (!app_custom.empty()) themed_names.push_back(app_custom);
        themed_names.push_back("application-x-desktop");
        themed_names.push_back("application-x-executable");
    } else {
        std::string ct = type_from_name(name_for_type);
        // Try a GIO content-type icon first by resolving its themed icon names.
        GIcon* gicon = g_content_type_get_icon(ct.c_str());
        if (gicon) {
            if (G_IS_THEMED_ICON(gicon)) {
                const gchar* const* inames = g_themed_icon_get_names(G_THEMED_ICON(gicon));
                for (int i = 0; inames && inames[i]; ++i) themed_names.push_back(inames[i]);
            }
            g_object_unref(gicon);
        }
        if (ct == "text/plain") themed_names.push_back("text-x-generic");
        themed_names.push_back("text-x-generic");
    }

    if (!themed_names.empty()) pb = load_themed_icon(themed_names, kIconSize);
    if (pb) {
        std::string saved = save_pixbuf_cache(pb, "theme", key);
        g_object_unref(pb);
        if (!saved.empty()) return "file://" + url_encode_path(saved);
    }

    // Fallback: deterministic built-in bitmap so icons always render even without a theme/display.
    std::string fk = (eff_kind == "folder" || eff_kind == "home" || eff_kind == "trash" || eff_kind == "app")
                         ? eff_kind
                         : "file";
    std::string fallback = cached_path_for("fallback", fk);
    pb = load_or_make_fallback_icon(fk);
    if (pb) {
        g_object_unref(pb);
        return "file://" + url_encode_path(fallback);
    }
    return "";
}

void DesktopIcons::refresh() {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    std::vector<DesktopItem> next;
    struct Entry {
        std::string name;
        bool is_dir = false;
    };
    std::vector<Entry> entries;
    if (fs::is_directory(dir_, ec)) {
        for (fs::directory_iterator it(dir_, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            const fs::path& p = it->path();
            std::string name = p.filename().string();
            if (is_hidden_name(name)) continue;
            std::error_code sec;
            fs::file_status st = fs::symlink_status(p, sec);
            if (sec) continue;
            bool is_dir = fs::is_directory(p, sec);
            entries.push_back({name, is_dir});
        }
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.is_dir != b.is_dir) return a.is_dir > b.is_dir;
        std::string la = to_lower(a.name), lb = to_lower(b.name);
        if (la != lb) return la < lb;
        return a.name < b.name;
    });
    if (entries.size() > kMaxEntries) entries.resize(kMaxEntries);

    int next_id = 1;
    for (const auto& e : entries) {
        DesktopItem item;
        item.id = next_id++;
        item.name = e.name;
        item.path = (dir_ / e.name).string();
        item.is_dir = e.is_dir;
        if (e.is_dir) {
            item.kind = "folder";
        } else if (lower_ext(e.name) == ".desktop") {
            item.kind = "app";
        } else {
            item.kind = "file";
        }
        item.icon_uri = icon_uri_for(fs::path(item.path), item.name, item.kind);
        next.push_back(std::move(item));
    }
    // Home and Trash pseudo-items are always available.
    {
        DesktopItem home;
        home.id = next_id++;
        home.name = "Home";
        home.path = home_dir_str();
        home.is_dir = true;
        home.kind = "special";
        home.special = "home";
        home.icon_uri = icon_uri_for({}, "Home", "home");
        next.push_back(std::move(home));
    }
    {
        DesktopItem trash;
        trash.id = next_id++;
        trash.name = "Trash";
        trash.kind = "special";
        trash.special = "trash";
        trash.is_dir = true;
        trash.icon_uri = icon_uri_for({}, "Trash", "trash");
        next.push_back(std::move(trash));
    }

    items_ = std::move(next);
    std::string new_payload = build_payload();
    bool changed = new_payload != payload_;
    payload_ = std::move(new_payload);
    if (changed && on_change_) on_change_();
}

const DesktopItem* DesktopIcons::find_by_id(int id) const {
    for (const auto& it : items_)
        if (it.id == id) return &it;
    return nullptr;
}

std::string DesktopIcons::payload_json_with_insets(const ScreenInsets& inset) const {
    return build_payload(inset.top, inset.left, inset.right, inset.bottom);
}

std::string DesktopIcons::build_payload(int top, int left, int right, int bottom) const {
    std::ostringstream os;
    os << "{\"dir\":" << json_string_escape(dir_.string()) << ",\"icon_size\":" << kIconSize
       << ",\"inset\":{\"top\":" << std::max(0, top) << ",\"left\":" << std::max(0, left)
       << ",\"right\":" << std::max(0, right) << ",\"bottom\":" << std::max(0, bottom) << "},\"items\":[";
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& it = items_[i];
        if (i) os << ",";
        os << "{\"id\":" << it.id << ",\"name\":" << json_string_escape(it.name)
           << ",\"path\":" << json_string_escape(it.path) << ",\"icon_uri\":" << json_string_escape(it.icon_uri)
           << ",\"kind\":" << json_string_escape(it.kind) << ",\"special\":" << json_string_escape(it.special)
           << ",\"is_dir\":" << (it.is_dir ? "true" : "false") << "}";
    }
    os << "]}";
    return os.str();
}

bool DesktopIcons::copy_recursive(const fs::path& src, const fs::path& dst, std::string* error) {
    std::error_code ec;
    fs::file_status st = fs::symlink_status(src, ec);
    if (ec) {
        if (error) *error = "cannot read " + src.string() + ": " + ec.message();
        return false;
    }
    if (fs::is_symlink(st)) {
        fs::path target = fs::read_symlink(src, ec);
        if (ec) {
            if (error) *error = "cannot read symlink " + src.string();
            return false;
        }
        fs::create_symlink(target, dst, ec);
        if (ec) {
            if (error) *error = "cannot create symlink " + dst.string() + ": " + ec.message();
            return false;
        }
        return true;
    }
    if (fs::is_directory(st)) {
        fs::create_directories(dst, ec);
        if (ec) {
            if (error) *error = "cannot create folder " + dst.string() + ": " + ec.message();
            return false;
        }
        for (fs::directory_iterator it(src, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
             it.increment(ec)) {
            const fs::path& child = it->path();
            if (!copy_recursive(child, dst / child.filename(), error)) return false;
        }
        if (ec) {
            if (error) *error = "cannot read folder " + src.string() + ": " + ec.message();
            return false;
        }
        return true;
    }
    if (fs::is_regular_file(st)) {
        if (!dst.parent_path().empty()) fs::create_directories(dst.parent_path(), ec);
        ec.clear();
        fs::copy_file(src, dst, fs::copy_options::none, ec);
        if (ec) {
            if (error) *error = "cannot copy " + src.filename().string() + ": " + ec.message();
            return false;
        }
        return true;
    }
    if (error) *error = "unsupported file type: " + src.filename().string();
    return false;
}

bool DesktopIcons::trash_file(const fs::path& path, std::string* error) {
    GFile* file = g_file_new_for_path(path.c_str());
    GError* err = nullptr;
    gboolean ok = g_file_trash(file, nullptr, &err);
    g_object_unref(file);
    if (ok) {
        if (err) g_error_free(err);
        return true;
    }
    std::string gio_msg = err ? err->message : "unknown error";
    if (err) g_error_free(err);

    // GIO refuses to trash files on system-internal mounts (for example a
    // tmpfs desktop). Fall back to the freedesktop home-trash layout so files
    // are still moved out of the Desktop instead of deleted.
    std::error_code ec;
    fs::path abs = fs::absolute(path, ec);
    if (ec) abs = path;
    const char* xdg_data = std::getenv("XDG_DATA_HOME");
    fs::path data_home = (xdg_data && *xdg_data) ? fs::path(xdg_data) : fs::path(home_dir_str()) / ".local" / "share";
    fs::path trash = data_home / "Trash";
    fs::path files_dir = trash / "files";
    fs::path info_dir = trash / "info";
    fs::create_directories(files_dir, ec);
    if (!ec) fs::create_directories(info_dir, ec);
    if (ec) {
        if (error) *error = "cannot move to Trash: " + gio_msg;
        return false;
    }

    bool is_dir = fs::is_directory(fs::symlink_status(path, ec));
    std::string base = path.filename().string();
    if (base.empty()) base = "item";
    std::string stem = base, ext;
    if (!is_dir) {
        std::size_t dot = base.rfind('.');
        if (dot != std::string::npos && dot > 0) {
            stem = base.substr(0, dot);
            ext = base.substr(dot);
        }
    }
    std::string final_name;
    for (int n = 1; n < 10000; ++n) {
        std::string cand = n == 1 ? base : stem + " (" + std::to_string(n) + ")" + ext;
        std::error_code fec;
        if (!fs::exists(files_dir / cand, fec) && !fs::exists(info_dir / (cand + ".trashinfo"), fec)) {
            final_name = cand;
            break;
        }
    }
    if (final_name.empty()) {
        if (error) *error = "cannot move to Trash: " + gio_msg;
        return false;
    }
    fs::path dest = files_dir / final_name;
    GFile* src = g_file_new_for_path(path.c_str());
    GFile* dst = g_file_new_for_path(dest.c_str());
    GError* merr = nullptr;
    gboolean moved = g_file_move(src, dst, G_FILE_COPY_NOFOLLOW_SYMLINKS, nullptr, nullptr, nullptr, &merr);
    g_object_unref(src);
    g_object_unref(dst);
    if (!moved) {
        std::string msg = merr ? merr->message : gio_msg;
        if (merr) g_error_free(merr);
        if (error) *error = "cannot move to Trash: " + msg;
        return false;
    }
    if (merr) g_error_free(merr);

    std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    char date[32];
    std::strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &tm);
    std::string info = "[Trash Info]\nPath=" + url_encode_path(abs.string()) + "\nDeletionDate=" + date + "\n";
    if (!write_file_atomic(info_dir / (final_name + ".trashinfo"), info)) {
        // Roll back so the file never disappears without a trash entry.
        GFile* back_src = g_file_new_for_path(dest.c_str());
        GFile* back_dst = g_file_new_for_path(path.c_str());
        g_file_move(back_src, back_dst, G_FILE_COPY_NOFOLLOW_SYMLINKS, nullptr, nullptr, nullptr, nullptr);
        g_object_unref(back_src);
        g_object_unref(back_dst);
        if (error) *error = "cannot move to Trash: failed to write trash metadata";
        return false;
    }
    return true;
}

std::string DesktopIcons::unique_name_for_import(const fs::path& dir, const fs::path& src) {
    std::string name = src.filename().string();
    if (name.empty()) name = "item";
    bool is_dir = false;
    std::error_code ec;
    fs::file_status st = fs::symlink_status(src, ec);
    is_dir = fs::is_directory(st);
    return unique_name(dir, name, is_dir, !is_dir);
}

int DesktopIcons::import_paths(const std::vector<fs::path>& sources, std::vector<std::string>* errors) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    int imported = 0;
    for (const auto& src : sources) {
        std::error_code sec;
        if (!fs::exists(src, sec) && !fs::is_symlink(fs::symlink_status(src, sec))) {
            if (errors) errors->push_back("not found: " + src.string());
            continue;
        }
        // Refuse to copy a folder that contains the Desktop directory (would recurse into itself).
        if (fs::is_directory(src, sec)) {
            fs::path a = fs::weakly_canonical(src, sec);
            fs::path b = fs::weakly_canonical(dir_, sec);
            if (!sec && path_within(a, b)) {
                if (errors) errors->push_back("cannot copy a folder that contains the Desktop: " + src.string());
                continue;
            }
        }
        std::string target_name = unique_name_for_import(dir_, src);
        fs::path dst = dir_ / target_name;
        std::error_code eqec;
        if (fs::equivalent(src, dst, eqec)) {
            if (errors) errors->push_back("source and destination are the same: " + src.string());
            continue;
        }
        std::string err;
        if (!copy_recursive(src, dst, &err)) {
            if (errors) errors->push_back(err);
            continue;
        }
        ++imported;
    }
    refresh();
    return imported;
}

DesktopResult DesktopIcons::open_item(const DesktopItem& item, GtkWindow* parent) const {
    (void)parent;
    std::string target;
    if (item.special == "trash") {
        target = "trash:///";
    } else if (item.special == "home") {
        target = home_dir_str();
    } else {
        if (item.path.empty()) return {false, "item has no path"};
        fs::path p(item.path);
        std::error_code ec;
        if (!fs::exists(p, ec) && !fs::is_symlink(fs::symlink_status(p, ec))) {
            return {false, "the item no longer exists"};
        }
        // Only ever launch items that live directly inside the Desktop directory.
        if (p.parent_path().lexically_normal() != dir_) return {false, "item is outside the Desktop folder"};
        target = p.string();
    }
    gchar* argv[] = {const_cast<gchar*>("xdg-open"), const_cast<gchar*>(target.c_str()), nullptr};
    GError* err = nullptr;
    gboolean spawned = g_spawn_async(
        nullptr, argv, nullptr,
        static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL), nullptr,
        nullptr, nullptr, &err);
    if (spawned) {
        if (err) g_error_free(err);
        return {true, ""};
    }
    std::string spawn_msg = err ? err->message : "failed to launch xdg-open";
    if (err) g_error_free(err);
    // Fallback to GIO's default handler if xdg-open is unavailable.
    std::string uri = item.special == "trash" ? std::string("trash:///") : "file://" + url_encode_path(target);
    GError* gerr = nullptr;
    gboolean launched = g_app_info_launch_default_for_uri(uri.c_str(), nullptr, &gerr);
    if (launched) {
        if (gerr) g_error_free(gerr);
        return {true, ""};
    }
    std::string msg = gerr ? gerr->message : spawn_msg;
    if (gerr) g_error_free(gerr);
    return {false, "cannot open: " + msg};
}

DesktopResult DesktopIcons::rename_item(const DesktopItem& item, const std::string& new_name) {
    if (item.kind == "special" || !item.special.empty()) return {false, "special desktop items cannot be renamed"};
    if (!is_valid_entry_name(new_name)) return {false, "invalid name (empty, containing '/', '.' or '..')"};
    if (new_name == item.name) return {true, ""};
    std::error_code ec;
    fs::path src(item.path);
    if (src.parent_path().lexically_normal() != dir_) return {false, "item is outside the Desktop folder"};
    fs::file_status st = fs::symlink_status(src, ec);
    if (ec) return {false, "the item no longer exists"};
    fs::path dst = dir_ / new_name;
    std::error_code tex;
    if (fs::exists(fs::symlink_status(dst, tex)) || (st.type() != fs::file_type::not_found && fs::exists(dst, tex))) {
        return {false, "an item named \"" + new_name + "\" already exists"};
    }
    fs::rename(src, dst, ec);
    if (ec) return {false, "rename failed: " + ec.message()};
    refresh();
    return {true, ""};
}

DesktopResult DesktopIcons::trash_item(const DesktopItem& item) {
    if (item.kind == "special" || !item.special.empty()) return {false, "special desktop items cannot be moved to Trash"};
    fs::path p(item.path);
    if (p.parent_path().lexically_normal() != dir_) return {false, "item is outside the Desktop folder"};
    std::error_code ec;
    if (!fs::exists(p, ec) && !fs::is_symlink(fs::symlink_status(p, ec))) {
        return {false, "the item no longer exists"};
    }
    std::string err;
    if (!trash_file(p, &err)) return {false, err};
    refresh();
    return {true, ""};
}

DesktopResult DesktopIcons::create_folder(const std::string& name, fs::path* created) {
    std::string desired = trim(name);
    if (desired.empty()) desired = "New Folder";
    if (!is_valid_entry_name(desired)) return {false, "invalid folder name (empty, containing '/', '.' or '..')"};
    std::error_code ec;
    fs::create_directories(dir_, ec);
    std::string final_name = unique_name(dir_, desired, true, false);
    fs::path p = dir_ / final_name;
    if (!fs::create_directory(p, ec)) {
        return {false, "cannot create folder: " + (ec ? ec.message() : std::string("already exists"))};
    }
    if (created) *created = p;
    refresh();
    return {true, ""};
}

void DesktopIcons::show_error_dialog(GtkWindow* parent, const std::string& title, const std::string& message) {
    GtkWidget* dlg = gtk_message_dialog_new(parent, static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
                                            GTK_MESSAGE_ERROR, GTK_BUTTONS_OK, "%s", message.c_str());
    gtk_window_set_title(GTK_WINDOW(dlg), title.c_str());
    gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
}

void DesktopIcons::prompt_rename(const DesktopItem& item, GtkWindow* parent) {
    if (item.kind == "special" || !item.special.empty()) return;
    GtkWidget* dlg = gtk_dialog_new_with_buttons("Rename", parent,
                                                 static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
                                                 "_Cancel", GTK_RESPONSE_CANCEL, "_Rename", GTK_RESPONSE_ACCEPT, nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkWidget* area = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);
    gtk_container_add(GTK_CONTAINER(box), gtk_label_new("New name:"));
    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_entry_set_width_chars(GTK_ENTRY(entry), 34);
    gtk_entry_set_text(GTK_ENTRY(entry), item.name.c_str());
    gtk_editable_select_region(GTK_EDITABLE(entry), 0, -1);
    gtk_container_add(GTK_CONTAINER(box), entry);
    gtk_container_add(GTK_CONTAINER(area), box);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        std::string new_name = gtk_entry_get_text(GTK_ENTRY(entry));
        gtk_widget_destroy(dlg);
        DesktopResult r = rename_item(item, new_name);
        if (!r.ok) show_error_dialog(parent, "Rename failed", r.message);
        return;
    }
    gtk_widget_destroy(dlg);
}

void DesktopIcons::prompt_new_folder(GtkWindow* parent) {
    GtkWidget* dlg = gtk_dialog_new_with_buttons("New Folder", parent,
                                                 static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
                                                 "_Cancel", GTK_RESPONSE_CANCEL, "_Create", GTK_RESPONSE_ACCEPT, nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkWidget* area = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);
    gtk_container_add(GTK_CONTAINER(box), gtk_label_new("Folder name:"));
    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_entry_set_width_chars(GTK_ENTRY(entry), 34);
    std::string prefill = unique_name(dir_, "New Folder", true, false);
    gtk_entry_set_text(GTK_ENTRY(entry), prefill.c_str());
    gtk_editable_select_region(GTK_EDITABLE(entry), 0, -1);
    gtk_container_add(GTK_CONTAINER(box), entry);
    gtk_container_add(GTK_CONTAINER(area), box);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        std::string name = gtk_entry_get_text(GTK_ENTRY(entry));
        gtk_widget_destroy(dlg);
        DesktopResult r = create_folder(name);
        if (!r.ok) show_error_dialog(parent, "New Folder failed", r.message);
        return;
    }
    gtk_widget_destroy(dlg);
}

bool DesktopIcons::handle_message(const std::string& message_json, GtkWindow* parent) {
    std::string action;
    int id = 0;
    try {
        JDoc doc = JDoc::parse(message_json, "desktop message");
        JsonObject* o = doc.obj();
        action = to_lower(trim(jstr(o, "action")));
        id = static_cast<int>(jint(o, "id", 0));
    } catch (const std::exception&) {
        return false;
    }
    if (action.empty()) return false;
    if (action == "refresh") {
        refresh();
        return true;
    }
    if (action == "new_folder" || action == "new-folder" || action == "newfolder") {
        prompt_new_folder(parent);
        return true;
    }
    const DesktopItem* item = find_by_id(id);
    if (!item) return false;
    DesktopItem copy = *item; // refresh inside actions invalidates the pointer
    if (action == "open" || action == "activate") {
        DesktopResult r = open_item(copy, parent);
        if (!r.ok && !copy.special.empty()) show_error_dialog(parent, "Open failed", r.message);
        return true;
    }
    if (action == "rename") {
        prompt_rename(copy, parent);
        return true;
    }
    if (action == "trash" || action == "delete") {
        DesktopResult r = trash_item(copy);
        if (!r.ok && copy.special.empty()) show_error_dialog(parent, "Move to Trash failed", r.message);
        return true;
    }
    return false;
}

void DesktopIcons::start_monitor() {
    if (monitor_) return;
    std::error_code ec;
    fs::create_directories(dir_, ec);
    GFile* f = g_file_new_for_path(dir_.c_str());
    GError* err = nullptr;
    GFileMonitor* m = g_file_monitor_directory(f, G_FILE_MONITOR_WATCH_MOVES, nullptr, &err);
    g_object_unref(f);
    if (err) {
        g_printerr("livewall: desktop monitor failed: %s\n", err->message);
        g_error_free(err);
    }
    if (!m) return;
    monitor_ = m;
    g_signal_connect(monitor_, "changed", G_CALLBACK(on_dir_changed), this);
}

void DesktopIcons::stop_monitor() {
    if (debounce_source_) {
        g_source_remove(debounce_source_);
        debounce_source_ = 0;
    }
    if (monitor_) {
        g_signal_handlers_disconnect_by_data(monitor_, this);
        g_file_monitor_cancel(monitor_);
        g_object_unref(monitor_);
        monitor_ = nullptr;
    }
}

void DesktopIcons::on_dir_changed(GFileMonitor* monitor, GFile* file, GFile* other, GFileMonitorEvent event,
                                  gpointer data) {
    (void)monitor;
    (void)file;
    (void)other;
    (void)event;
    auto* self = static_cast<DesktopIcons*>(data);
    if (!self) return;
    if (self->debounce_source_) g_source_remove(self->debounce_source_);
    self->debounce_source_ = g_timeout_add(250, on_debounce, self);
}

gboolean DesktopIcons::on_debounce(gpointer data) {
    auto* self = static_cast<DesktopIcons*>(data);
    if (!self) return G_SOURCE_REMOVE;
    self->debounce_source_ = 0;
    self->refresh();
    // refresh() may run callbacks that stop the monitor; don't touch self afterwards.
    return G_SOURCE_REMOVE;
}

ScreenInsets workarea_insets_for_monitor(int mon_x, int mon_y, int mon_width, int mon_height) {
    ScreenInsets inset;
    WorkAreaRect wa = read_workarea();
    if (!wa.valid) return inset;
    int x = std::max(0, mon_x), y = std::max(0, mon_y);
    int w = std::max(1, mon_width), h = std::max(1, mon_height);
    int wa_x = static_cast<int>(wa.x), wa_y = static_cast<int>(wa.y);
    int wa_w = static_cast<int>(wa.w), wa_h = static_cast<int>(wa.h);
    // Only apply if the work area overlaps this monitor at all.
    if (wa_x >= x + w || wa_x + wa_w <= x || wa_y >= y + h || wa_y + wa_h <= y) return inset;
    inset.left = std::max(0, std::min(w, wa_x - x));
    inset.top = std::max(0, std::min(h, wa_y - y));
    inset.right = std::max(0, std::min(w, (x + w) - (wa_x + wa_w)));
    inset.bottom = std::max(0, std::min(h, (y + h) - (wa_y + wa_h)));
    return inset;
}

std::string workarea_signature() {
    WorkAreaRect wa = read_workarea();
    if (!wa.valid) return "";
    return std::to_string(wa.x) + "," + std::to_string(wa.y) + "," + std::to_string(wa.w) + "," +
           std::to_string(wa.h);
}

bool xfdesktop_is_running() {
    return xfdesktop_window() != 0;
}

bool xfdesktop_quit(std::string* error) {
    if (!xfdesktop_is_running()) return true;
    gchar* argv[] = {const_cast<gchar*>("xfdesktop"), const_cast<gchar*>("--quit"), nullptr};
    GError* err = nullptr;
    gboolean ok = g_spawn_sync(nullptr, argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, nullptr, nullptr,
                               &err);
    if (err) {
        if (error) *error = err->message;
        g_error_free(err);
    }
    (void)ok;
    for (int i = 0; i < 50; ++i) {
        if (!xfdesktop_is_running()) return true;
        g_usleep(50 * 1000);
    }
    if (error) *error = "xfdesktop did not exit";
    return false;
}

bool xfdesktop_start(std::string* error) {
    if (xfdesktop_is_running()) return true;
    gchar* argv[] = {const_cast<gchar*>("xfdesktop"), nullptr};
    GError* err = nullptr;
    gboolean ok = g_spawn_async(nullptr, argv, nullptr,
                                static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL |
                                                         G_SPAWN_STDERR_TO_DEV_NULL),
                                nullptr, nullptr, nullptr, &err);
    if (!ok) {
        if (error) *error = err ? err->message : "cannot start xfdesktop";
        if (err) g_error_free(err);
        return false;
    }
    if (err) g_error_free(err);
    for (int i = 0; i < 60; ++i) {
        if (xfdesktop_is_running()) return true;
        g_usleep(50 * 1000);
    }
    if (error) *error = "xfdesktop did not start";
    return false;
}

} // namespace lw::engine
