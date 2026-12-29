#include "test_util.h"

#include "core/json_util.h"
#include "core/util.h"
#include "engine/desktop_icons.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <thread>

using namespace lw;
using namespace lw::engine;

namespace {

struct TempDir {
    fs::path path;
    TempDir(const std::string& prefix = "lw-icons-") {
        path = fs::temp_directory_path() / (prefix + random_hex(6));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

struct EnvGuard {
    std::string name;
    bool had = false;
    std::string old;
    explicit EnvGuard(const std::string& n) : name(n) {
        const char* v = std::getenv(n.c_str());
        if (v) {
            had = true;
            old = v;
        }
    }
    void set(const std::string& value) { g_setenv(name.c_str(), value.c_str(), TRUE); }
    void unset() { g_unsetenv(name.c_str()); }
    ~EnvGuard() {
        if (had) g_setenv(name.c_str(), old.c_str(), TRUE);
        else g_unsetenv(name.c_str());
    }
};

void write_text(const fs::path& p, const std::string& s) {
    std::ofstream out(p, std::ios::binary);
    out << s;
}

bool wait_for_file(const fs::path& p, double seconds = 3.0) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (std::chrono::steady_clock::now() < deadline) {
        if (fs::is_regular_file(p) && fs::file_size(p) > 0) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return false;
}

std::vector<std::string> names_of(const DesktopIcons& di) {
    std::vector<std::string> out;
    for (const auto& it : di.items()) out.push_back(it.name);
    return out;
}

void install_fake_xdg_open(const fs::path& root, const fs::path& out_file, EnvGuard& path_env) {
    fs::path bin = root / "bin";
    fs::create_directories(bin);
    fs::path script = bin / "xdg-open";
    write_text(script, "#!/bin/sh\nprintf '%s\\n' \"$1\" >> \"$STUB_OUT\"\n");
    fs::permissions(script, fs::perms::owner_all, fs::perm_options::replace);
    const char* old_path = std::getenv("PATH");
    path_env.set(std::string(bin.string()) + ":" + (old_path ? old_path : "/usr/bin:/bin"));
}

bool is_cached_uri_valid(const std::string& uri) {
    if (!starts_with(uri, "file://")) return false;
    std::string path = uri.substr(7);
    // Decode %20 etc. for our test paths (no percent-encoded bytes expected in cache dir).
    std::string decoded;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '%' && i + 2 < path.size()) {
            auto hexv = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0); };
            decoded.push_back(static_cast<char>(hexv(path[i + 1]) * 16 + hexv(path[i + 2])));
            i += 2;
        } else {
            decoded.push_back(path[i]);
        }
    }
    return fs::is_regular_file(decoded);
}

} // namespace

LW_TEST(desktop_icons_scan_sort_hidden_and_specials) {
    TempDir cache("lw-cache-");
    EnvGuard cache_env("LIVEWALL_CACHE_DIR");
    cache_env.set(cache.path.string());
    TempDir root;
    fs::path desktop = root.path / "Desktop";
    fs::create_directories(desktop / "Projects");
    fs::create_directories(desktop / "Archive");
    fs::create_directories(desktop / "archive-lower");
    write_text(desktop / "zeta.txt", "z");
    write_text(desktop / "Alpha.txt", "a");
    write_text(desktop / "notes.md", "n");
    write_text(desktop / ".hidden", "h");
    fs::create_directories(desktop / ".hidden-dir");
    write_text(desktop / "quote\"name.txt", "q");
    fs::create_symlink(desktop / "Projects", desktop / "link_projects");
    fs::create_symlink(desktop / "does-not-exist", desktop / "broken_link");

    DesktopIcons di(desktop);
    auto names = names_of(di);
    // Dirs first (case-insensitive), then files; hidden entries are skipped; Home/Trash last.
    std::vector<std::string> expected = {
        "Archive", "archive-lower", "link_projects", "Projects",
        "Alpha.txt", "broken_link", "notes.md", "quote\"name.txt", "zeta.txt",
        "Home", "Trash"};
    LW_CHECK_EQ(names.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) LW_CHECK_EQ(names[i], expected[i]);

    const auto& items = di.items();
    LW_CHECK(items[0].is_dir);
    LW_CHECK_EQ(items[0].kind, std::string("folder"));
    LW_CHECK(!items[4].is_dir);
    LW_CHECK_EQ(items[4].kind, std::string("file"));
    LW_CHECK(items[5].kind == "file");
    const auto& home = items[items.size() - 2];
    const auto& trash = items.back();
    LW_CHECK_EQ(home.kind, std::string("special"));
    LW_CHECK_EQ(home.special, std::string("home"));
    LW_CHECK_EQ(trash.kind, std::string("special"));
    LW_CHECK_EQ(trash.special, std::string("trash"));
    LW_CHECK_EQ(home.name, std::string("Home"));
    LW_CHECK_EQ(trash.name, std::string("Trash"));
    LW_CHECK(di.find_by_id(home.id) != nullptr);
    LW_CHECK(di.find_by_id(999999) == nullptr);
    // IDs are unique and start at 1.
    for (std::size_t i = 0; i < items.size(); ++i) LW_CHECK_EQ(items[i].id, static_cast<int>(i + 1));

    // Icon URLs resolve to existing cached files, including unicode/special names.
    for (const auto& it : items) LW_CHECK(is_cached_uri_valid(it.icon_uri));
    LW_CHECK_EQ(items[7].path, (desktop / "quote\"name.txt").string());

    // Payload is valid JSON with the right contents.
    JDoc payload = JDoc::parse(di.payload_json(), "payload");
    JsonObject* o = payload.obj();
    LW_CHECK_EQ(jstr(o, "dir"), desktop.string());
    JsonArray* arr = jarr(o, "items");
    LW_CHECK(arr != nullptr);
    LW_CHECK_EQ(static_cast<std::size_t>(json_array_get_length(arr)), expected.size());
    JsonObject* first = json_array_get_object_element(arr, 0);
    LW_CHECK_EQ(jstr(first, "name"), std::string("Archive"));
    LW_CHECK(jbool(first, "is_dir", false));
}

LW_TEST(desktop_icons_scan_caps_item_count) {
    TempDir cache("lw-cache-");
    EnvGuard cache_env("LIVEWALL_CACHE_DIR");
    cache_env.set(cache.path.string());
    TempDir root;
    fs::path desktop = root.path / "Desktop";
    fs::create_directories(desktop);
    for (int i = 0; i < 230; ++i) write_text(desktop / ("file-" + std::to_string(1000 + i) + ".txt"), "x");
    DesktopIcons di(desktop);
    // 200 file entries + Home + Trash.
    LW_CHECK_EQ(di.items().size(), static_cast<std::size_t>(202));
    LW_CHECK_EQ(di.items()[0].name, std::string("file-1000.txt"));
    LW_CHECK_EQ(di.items()[199].name, std::string("file-1199.txt"));
    LW_CHECK_EQ(di.items()[200].name, std::string("Home"));
    LW_CHECK_EQ(di.items()[201].name, std::string("Trash"));
}

LW_TEST(desktop_icons_icon_resolution_fallback_and_desktop_file) {
    TempDir cache("lw-cache-");
    EnvGuard cache_env("LIVEWALL_CACHE_DIR");
    cache_env.set(cache.path.string());
    TempDir root;

    std::string txt_uri = DesktopIcons::icon_uri_for(root.path / "notes.txt", "notes.txt", "file");
    LW_CHECK(is_cached_uri_valid(txt_uri));
    // Repeated lookups are stable and use the icon cache.
    LW_CHECK_EQ(DesktopIcons::icon_uri_for(root.path / "other.txt", "other.txt", "file"), txt_uri);

    std::string folder_uri = DesktopIcons::icon_uri_for(root.path / "Folder", "Folder", "folder");
    LW_CHECK(is_cached_uri_valid(folder_uri));
    std::string home_uri = DesktopIcons::icon_uri_for({}, "Home", "home");
    LW_CHECK(is_cached_uri_valid(home_uri));
    std::string trash_uri = DesktopIcons::icon_uri_for({}, "Trash", "trash");
    LW_CHECK(is_cached_uri_valid(trash_uri));
    std::string special_home = DesktopIcons::icon_uri_for({}, "Home", "special");
    LW_CHECK_EQ(special_home, home_uri);
    std::string app_uri = DesktopIcons::icon_uri_for(root.path / "app.desktop", "app.desktop", "app");
    LW_CHECK(is_cached_uri_valid(app_uri));

    // .desktop files with an absolute Icon= path use that image directly.
    fs::path custom = root.path / "custom-icon.png";
    GdkPixbuf* pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, 16, 16);
    gdk_pixbuf_fill(pb, 0x112233ff);
    GError* err = nullptr;
    gdk_pixbuf_save(pb, custom.c_str(), "png", &err, nullptr);
    if (err) g_error_free(err);
    g_object_unref(pb);
    write_text(root.path / "custom.desktop", "[Desktop Entry]\nType=Application\nName=Custom\nIcon=" + custom.string() + "\n");
    std::string custom_uri = DesktopIcons::icon_uri_for(root.path / "custom.desktop", "custom.desktop", "app");
    LW_CHECK_EQ(custom_uri, file_uri(custom));

    // URL encoding escapes spaces and non-ASCII bytes.
    LW_CHECK_EQ(DesktopIcons::url_encode_path("/a b/c#d"), std::string("/a%20b/c%23d"));
    LW_CHECK_EQ(DesktopIcons::url_encode_path("/tmp/ä"), std::string("/tmp/%C3%A4"));
}

LW_TEST(desktop_icons_rename_validation_and_success) {
    TempDir cache("lw-cache-");
    EnvGuard cache_env("LIVEWALL_CACHE_DIR");
    cache_env.set(cache.path.string());
    TempDir root;
    fs::path desktop = root.path / "Desktop";
    fs::create_directories(desktop / "Other");
    write_text(desktop / "one.txt", "1");
    write_text(desktop / "two.txt", "2");
    DesktopIcons di(desktop);
    auto find_item = [&](const std::string& name) -> DesktopItem {
        for (const auto& it : di.items())
            if (it.name == name) return it;
        return {};
    };
    DesktopItem one = find_item("one.txt");
    LW_CHECK(!one.name.empty());

    LW_CHECK(!di.rename_item(one, "").ok);
    LW_CHECK(!di.rename_item(one, "a/b").ok);
    LW_CHECK(!di.rename_item(one, ".").ok);
    LW_CHECK(!di.rename_item(one, "..").ok);
    LW_CHECK(!di.rename_item(one, "two.txt").ok);
    LW_CHECK(!di.rename_item(one, "Other").ok);
    LW_CHECK(fs::exists(desktop / "one.txt"));
    LW_CHECK(fs::exists(desktop / "two.txt"));

    DesktopResult ok = di.rename_item(one, "renamed.txt");
    LW_CHECK(ok.ok);
    LW_CHECK(!fs::exists(desktop / "one.txt"));
    LW_CHECK(fs::exists(desktop / "renamed.txt"));
    auto names = names_of(di);
    LW_CHECK(std::find(names.begin(), names.end(), "renamed.txt") != names.end());
    LW_CHECK(std::find(names.begin(), names.end(), "one.txt") == names.end());

    DesktopItem home = find_item("Home");
    LW_CHECK(!di.rename_item(home, "MyHome").ok);
    LW_CHECK(!di.trash_item(home).ok);
    DesktopItem trash = find_item("Trash");
    LW_CHECK(!di.trash_item(trash).ok);

    LW_CHECK(!DesktopIcons::is_valid_entry_name(""));
    LW_CHECK(!DesktopIcons::is_valid_entry_name("."));
    LW_CHECK(!DesktopIcons::is_valid_entry_name(".."));
    LW_CHECK(!DesktopIcons::is_valid_entry_name("foo/bar"));
    LW_CHECK(!DesktopIcons::is_valid_entry_name(std::string(300, 'a')));
    LW_CHECK(!DesktopIcons::is_valid_entry_name(std::string("bad\nname")));
    LW_CHECK(DesktopIcons::is_valid_entry_name("a normal name.txt"));
}

LW_TEST(desktop_icons_trash_removes_item) {
    TempDir cache("lw-cache-");
    EnvGuard cache_env("LIVEWALL_CACHE_DIR");
    cache_env.set(cache.path.string());
    TempDir root;
    TempDir xdg_data("lw-xdgdata-");
    EnvGuard data_env("XDG_DATA_HOME");
    data_env.set(xdg_data.path.string());
    fs::path desktop = root.path / "Desktop";
    fs::create_directories(desktop / "TrashableDir");
    write_text(desktop / "TrashableDir" / "inside.txt", "x");
    write_text(desktop / "trash-me.txt", "bye");
    write_text(desktop / "keep.txt", "stay");
    DesktopIcons di(desktop);

    DesktopItem item;
    for (const auto& it : di.items())
        if (it.name == "trash-me.txt") item = it;
    LW_CHECK(!item.name.empty());
    DesktopResult r = di.trash_item(item);
    LW_CHECK_EQ(r.message, std::string(""));
    LW_CHECK(r.ok);
    LW_CHECK(!fs::exists(desktop / "trash-me.txt"));
    LW_CHECK(fs::exists(desktop / "keep.txt"));
    bool still_listed = false;
    for (const auto& it : di.items())
        if (it.name == "trash-me.txt") still_listed = true;
    LW_CHECK(!still_listed);

    DesktopItem dir_item;
    for (const auto& it : di.items())
        if (it.name == "TrashableDir") dir_item = it;
    LW_CHECK(!dir_item.name.empty());
    LW_CHECK(di.trash_item(dir_item).ok);
    LW_CHECK(!fs::exists(desktop / "TrashableDir"));
}

LW_TEST(desktop_icons_new_folder_unique_naming) {
    TempDir cache("lw-cache-");
    EnvGuard cache_env("LIVEWALL_CACHE_DIR");
    cache_env.set(cache.path.string());
    TempDir root;
    fs::path desktop = root.path / "Desktop";
    fs::create_directories(desktop);
    DesktopIcons di(desktop);

    fs::path created;
    DesktopResult r1 = di.create_folder("New Folder", &created);
    LW_CHECK(r1.ok);
    LW_CHECK_EQ(created, desktop / "New Folder");
    LW_CHECK(fs::is_directory(desktop / "New Folder"));

    fs::path created2;
    DesktopResult r2 = di.create_folder("New Folder", &created2);
    LW_CHECK(r2.ok);
    LW_CHECK_EQ(created2, desktop / "New Folder (2)");
    LW_CHECK(fs::is_directory(desktop / "New Folder (2)"));

    fs::path created3;
    LW_CHECK(di.create_folder("", &created3).ok);
    LW_CHECK_EQ(created3, desktop / "New Folder (3)");

    fs::path created4;
    LW_CHECK(di.create_folder("  Projects 2026  ", &created4).ok);
    LW_CHECK_EQ(created4, desktop / "Projects 2026");

    LW_CHECK(!di.create_folder("bad/name").ok);
    LW_CHECK(!di.create_folder("..").ok);

    auto names = names_of(di);
    LW_CHECK(std::find(names.begin(), names.end(), "New Folder") != names.end());
    LW_CHECK(std::find(names.begin(), names.end(), "New Folder (2)") != names.end());
    LW_CHECK(std::find(names.begin(), names.end(), "New Folder (3)") != names.end());
    LW_CHECK(std::find(names.begin(), names.end(), "Projects 2026") != names.end());

    write_text(desktop / "report.txt", "x");
    LW_CHECK_EQ(DesktopIcons::unique_name(desktop, "report.txt", false, true), std::string("report (2).txt"));
    LW_CHECK_EQ(DesktopIcons::unique_name(desktop, "New Folder", true, false), std::string("New Folder (4)"));
}

LW_TEST(desktop_icons_import_paths_copies_with_unique_names) {
    TempDir cache("lw-cache-");
    EnvGuard cache_env("LIVEWALL_CACHE_DIR");
    cache_env.set(cache.path.string());
    TempDir root;
    fs::path desktop = root.path / "Desktop";
    fs::create_directories(desktop);
    write_text(desktop / "report.txt", "original");
    fs::path inbox = root.path / "inbox";
    fs::create_directories(inbox / "photos" / "nested");
    write_text(inbox / "report.txt", "new copy");
    write_text(inbox / "photos" / "nested" / "a.jpg", "jpg");
    fs::create_symlink("/nonexistent/target", inbox / "link");

    DesktopIcons di(desktop);
    std::vector<std::string> errors;
    int n = di.import_paths({inbox / "report.txt", inbox / "photos", inbox / "link", inbox / "missing"}, &errors);
    LW_CHECK_EQ(n, 3);
    LW_CHECK_EQ(errors.size(), static_cast<std::size_t>(1));
    LW_CHECK_EQ(fs::path((desktop / "report.txt")).string(), (desktop / "report.txt").string());
    std::string original;
    read_file(desktop / "report.txt", original);
    LW_CHECK_EQ(original, std::string("original"));
    LW_CHECK(fs::exists(desktop / "report (2).txt"));
    std::string copied;
    read_file(desktop / "report (2).txt", copied);
    LW_CHECK_EQ(copied, std::string("new copy"));
    LW_CHECK(fs::is_directory(desktop / "photos" / "nested"));
    LW_CHECK(fs::is_regular_file(desktop / "photos" / "nested" / "a.jpg"));
    LW_CHECK(fs::is_symlink(desktop / "link"));
    auto names = names_of(di);
    LW_CHECK(std::find(names.begin(), names.end(), "report (2).txt") != names.end());
    LW_CHECK(std::find(names.begin(), names.end(), "photos") != names.end());

    // Importing a folder that contains the Desktop would recurse forever; reject it.
    errors.clear();
    int n2 = di.import_paths({root.path}, &errors);
    LW_CHECK_EQ(n2, 0);
    LW_CHECK_EQ(errors.size(), static_cast<std::size_t>(1));
}

LW_TEST(desktop_icons_open_targets_and_messages) {
    TempDir cache("lw-cache-");
    EnvGuard cache_env("LIVEWALL_CACHE_DIR");
    cache_env.set(cache.path.string());
    TempDir root;
    fs::path desktop = root.path / "Desktop";
    fs::create_directories(desktop / "Folder");
    write_text(desktop / "doc.txt", "hello");
    write_text(desktop / "launch.desktop", "[Desktop Entry]\nType=Application\nName=Test\nExec=/bin/true\n");

    fs::path stub_out = root.path / "xdg-open.out";
    EnvGuard path_env("PATH");
    EnvGuard stub_env("STUB_OUT");
    install_fake_xdg_open(root.path, stub_out, path_env);
    stub_env.set(stub_out.string());

    DesktopIcons di(desktop);
    auto find_item = [&](const std::string& name) -> DesktopItem {
        for (const auto& it : di.items())
            if (it.name == name) return it;
        return {};
    };
    LW_CHECK(di.open_item(find_item("doc.txt")).ok);
    LW_CHECK(wait_for_file(stub_out));
    LW_CHECK(di.open_item(find_item("Folder")).ok);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    LW_CHECK(di.open_item(find_item("launch.desktop")).ok);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    LW_CHECK(di.open_item(find_item("Home")).ok);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    LW_CHECK(di.open_item(find_item("Trash")).ok);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    std::string out;
    read_file(stub_out, out);
    LW_CHECK(out.find((desktop / "doc.txt").string()) != std::string::npos);
    LW_CHECK(out.find((desktop / "Folder").string()) != std::string::npos);
    LW_CHECK(out.find((desktop / "launch.desktop").string()) != std::string::npos);
    std::string home = std::getenv("HOME") ? std::getenv("HOME") : "";
    LW_CHECK(out.find(home) != std::string::npos);
    LW_CHECK(out.find("trash:///") != std::string::npos);

    // Messages: invalid/unknown return false, refresh is recognized.
    LW_CHECK(!di.handle_message("not json", nullptr));
    LW_CHECK(!di.handle_message("{\"action\":\"bogus\",\"id\":1}", nullptr));
    LW_CHECK(di.handle_message("{\"action\":\"refresh\"}", nullptr));
    LW_CHECK(!di.handle_message("{\"action\":\"open\",\"id\":9999}", nullptr));
    LW_CHECK(di.handle_message("{\"action\":\"open\",\"id\":1}", nullptr));
    std::this_thread::sleep_for(std::chrono::milliseconds(250));

    // Removed files cannot be opened.
    fs::remove(desktop / "doc.txt");
    DesktopItem stale = find_item("Folder");
    fs::remove_all(desktop / "Folder");
    LW_CHECK(!di.open_item(stale).ok);

    // A crafted item pointing outside the Desktop is rejected.
    DesktopItem outside;
    outside.name = "passwd";
    outside.path = "/etc/passwd";
    outside.kind = "file";
    LW_CHECK(!di.open_item(outside).ok);
}

LW_TEST(desktop_icons_resolve_desktop_dir) {
    TempDir root;
    EnvGuard direct("LIVEWALL_DESKTOP_DIR");
    EnvGuard xdg("XDG_DESKTOP_DIR");
    EnvGuard xdg_cfg("XDG_CONFIG_HOME");
    EnvGuard home("HOME");
    direct.unset();
    xdg.unset();
    home.set(root.path.string());
    xdg_cfg.set((root.path / "cfg").string());
    fs::create_directories(root.path / "cfg");
    LW_CHECK_EQ(DesktopIcons::resolve_desktop_dir(), root.path / "Desktop");

    xdg.set((root.path / "EnvDesktop").string());
    LW_CHECK_EQ(DesktopIcons::resolve_desktop_dir(), root.path / "EnvDesktop");
    xdg.unset();

    write_text(root.path / "cfg" / "user-dirs.dirs",
               "# comment\nXDG_DOWNLOAD_DIR=\"$HOME/Downloads\"\nXDG_DESKTOP_DIR=\"$HOME/MyDesktop\"\n");
    LW_CHECK_EQ(DesktopIcons::resolve_desktop_dir(), root.path / "MyDesktop");

    direct.set((root.path / "Direct").string());
    LW_CHECK_EQ(DesktopIcons::resolve_desktop_dir(), root.path / "Direct");
}
