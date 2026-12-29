#include "test_util.h"

#include "core/library.h"
#include "core/scenefmt.h"
#include "core/thumbnail.h"
#include "core/util.h"

#include <archive.h>
#include <archive_entry.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>

#include <fstream>

using namespace lw;

namespace {

struct TempDir {
    fs::path path;
    TempDir() {
        path = fs::temp_directory_path() / ("lw-lib-" + random_hex(6));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void make_png(const fs::path& path, int w = 64, int h = 48) {
    GdkPixbuf* pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, w, h);
    gdk_pixbuf_fill(pb, 0x3366ccff);
    GError* err = nullptr;
    gdk_pixbuf_save(pb, path.c_str(), "png", &err, nullptr);
    if (err) g_error_free(err);
    g_object_unref(pb);
}

bool make_video(const fs::path& path) {
    gchar* argv[] = {const_cast<gchar*>("ffmpeg"), const_cast<gchar*>("-y"), const_cast<gchar*>("-loglevel"),
                     const_cast<gchar*>("error"), const_cast<gchar*>("-f"), const_cast<gchar*>("lavfi"),
                     const_cast<gchar*>("-i"), const_cast<gchar*>("testsrc2=size=160x90:rate=15"),
                     const_cast<gchar*>("-t"), const_cast<gchar*>("0.8"), const_cast<gchar*>("-c:v"),
                     const_cast<gchar*>("libx264"), const_cast<gchar*>("-pix_fmt"), const_cast<gchar*>("yuv420p"),
                     const_cast<gchar*>("-preset"), const_cast<gchar*>("ultrafast"),
                     const_cast<gchar*>(path.c_str()), nullptr};
    gint status = 0;
    gboolean ok = g_spawn_sync(nullptr, argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, nullptr, &status, nullptr);
    return ok && g_spawn_check_wait_status(status, nullptr);
}

struct ZipEntry {
    std::string name;
    std::string data;
    mode_t type = AE_IFREG;
};

void write_zip(const fs::path& path, const std::vector<ZipEntry>& entries) {
    struct archive* a = archive_write_new();
    archive_write_set_format_zip(a);
    archive_write_open_filename(a, path.c_str());
    for (const auto& e : entries) {
        struct archive_entry* entry = archive_entry_new();
        archive_entry_set_pathname(entry, e.name.c_str());
        archive_entry_set_size(entry, static_cast<la_int64_t>(e.data.size()));
        archive_entry_set_filetype(entry, e.type);
        archive_entry_set_perm(entry, e.type == AE_IFLNK ? 0777 : 0644);
        archive_write_header(a, entry);
        if (!e.data.empty()) archive_write_data(a, e.data.data(), e.data.size());
        archive_entry_free(entry);
        archive_write_finish_entry(a);
    }
    archive_write_close(a);
    archive_write_free(a);
}

const char* kSceneJson = R"({"version":1,"background":"#0b1026","layers":[{"id":"t","type":"text","text":"Hi","x":960,"y":540,"size":64,"color":"#ffffff"}]})";

void make_builtin_scene(const fs::path& base, const std::string& id = "demo-scene") {
    fs::path d = base / id;
    fs::create_directories(d);
    std::string project = "{\"id\":\"" + id + "\",\"title\":\"Demo Scene\",\"type\":\"scene\",\"entry\":\"scene.json\",\"thumbnail\":\"preview.png\",\"author\":\"LiveWall\",\"description\":\"A test scene\",\"tags\":[\"scene\",\"test\"],\"settings\":[{\"key\":\"accent\",\"type\":\"color\",\"label\":\"Accent\",\"default\":\"#00ffcc\"}]}";
    write_file_atomic(d / "project.json", project);
    write_file_atomic(d / "scene.json", kSceneJson);
    thumb::placeholder_thumbnail(d / "preview.png", "Demo Scene", "scene");
}

std::size_t staging_leftovers(const fs::path& dir) {
    std::size_t n = 0;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return 0;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (starts_with(e.path().filename().string(), ".import-")) ++n;
    return n;
}

struct LibFixture {
    TempDir tmp;
    fs::path builtin = tmp.path / "builtin";
    fs::path user = tmp.path / "user" / "wallpapers";
    Library lib;
    LibFixture() : lib(builtin, user) { make_builtin_scene(builtin); lib.refresh(); }
};

} // namespace

LW_TEST(library_scan_and_list) {
    LibFixture f;
    LW_CHECK_EQ(f.lib.ids().size(), std::size_t(1));
    const Wallpaper* w = f.lib.get("demo-scene");
    LW_CHECK(w != nullptr && w->builtin);
    LW_CHECK_EQ(w->project.type, std::string("scene"));
    LW_CHECK(w->thumbnail_path().has_value());
    auto resolved = w->resolve_settings({{"accent", std::string("#ff0000")}, {"junk", 1.0}});
    LW_CHECK_EQ(resolved.size(), std::size_t(1));
    LW_CHECK_EQ(std::get<std::string>(resolved["accent"]), std::string("#ff0000"));
    LW_CHECK_EQ(f.lib.list("video").size(), std::size_t(0));
    LW_CHECK_EQ(f.lib.list("scene", "test").size(), std::size_t(1));
    LW_CHECK_EQ(f.lib.list("", "nomatch").size(), std::size_t(0));
    // invalid packages are reported, not fatal
    fs::create_directories(f.builtin / "bad-json");
    write_file_atomic(f.builtin / "bad-json" / "project.json", "{nope");
    fs::create_directories(f.builtin / "no-entry");
    write_file_atomic(f.builtin / "no-entry" / "project.json", R"({"id":"no-entry","title":"X","type":"web","entry":"index.html"})");
    fs::create_directories(f.builtin / "linked");
    write_file_atomic(f.builtin / "linked" / "project.json", R"({"id":"linked","title":"L","type":"web","entry":"index.html"})");
    write_file_atomic(f.tmp.path / "outside.html", "secret");
    fs::create_symlink(f.tmp.path / "outside.html", f.builtin / "linked" / "index.html");
    fs::create_directories(f.builtin / "zzz-dup");
    write_file_atomic(f.builtin / "zzz-dup" / "project.json", R"({"id":"demo-scene","title":"Dup","type":"scene","entry":"scene.json"})");
    write_file_atomic(f.builtin / "zzz-dup" / "scene.json", "{}");
    f.lib.refresh();
    LW_CHECK_EQ(f.lib.ids().size(), std::size_t(1));
    LW_CHECK_EQ(f.lib.errors().size(), std::size_t(4));
}

LW_TEST(library_import_image) {
    LibFixture f;
    fs::path src = f.tmp.path / "Sunset Photo.png";
    make_png(src, 200, 100);
    Wallpaper w = f.lib.import_file(src, "Sunset Photo");
    LW_CHECK_EQ(w.project.type, std::string("image"));
    LW_CHECK_EQ(w.id, std::string("sunset-photo"));
    LW_CHECK(!w.builtin);
    LW_CHECK_EQ(w.project.resolution, std::string("200x100"));
    LW_CHECK(w.thumbnail_path().has_value());
    std::string a, b;
    read_file(src, a);
    read_file(w.entry_path(), b);
    LW_CHECK(a == b);
    Wallpaper again = f.lib.import_file(src);
    LW_CHECK_EQ(again.id, std::string("sunset-photo-2"));
    Library lib2(f.builtin, f.user);
    LW_CHECK(lib2.get("sunset-photo") != nullptr);
}

LW_TEST(library_import_html_and_web_folder) {
    LibFixture f;
    fs::path html = f.tmp.path / "clocks.html";
    write_file_atomic(html, "<!doctype html><title>Clock</title><h1>Hi</h1>");
    Wallpaper w = f.lib.import_file(html);
    LW_CHECK_EQ(w.project.type, std::string("web"));
    LW_CHECK_EQ(w.project.entry, std::string("index.html"));
    LW_CHECK(w.thumbnail_path().has_value());
    // web folder with symlink leak
    fs::path folder = f.tmp.path / "my-site";
    fs::create_directories(folder / "js");
    write_file_atomic(folder / "index.html", "<script src='js/app.js'></script>");
    write_file_atomic(folder / "js" / "app.js", "console.log(1)");
    write_file_atomic(f.tmp.path / "secret.txt", "nope");
    fs::create_symlink(f.tmp.path / "secret.txt", folder / "leak.txt");
    Wallpaper site = f.lib.import_folder(folder, "My Site", "You", "desc");
    LW_CHECK_EQ(site.project.type, std::string("web"));
    LW_CHECK_EQ(site.project.title, std::string("My Site"));
    LW_CHECK(fs::is_regular_file(site.root / "js" / "app.js"));
    LW_CHECK(!fs::exists(site.root / "leak.txt"));
    fs::create_directories(f.tmp.path / "empty");
    LW_CHECK_THROWS(f.lib.import_folder(f.tmp.path / "empty"));
    fs::path bad = f.tmp.path / "file.xyz";
    write_file_atomic(bad, "x");
    LW_CHECK_THROWS(f.lib.import_file(bad));
    LW_CHECK_THROWS(f.lib.import_file(f.tmp.path / "missing.mp4"));
}

LW_TEST(library_import_video) {
    LibFixture f;
    fs::path src = f.tmp.path / "tide.mp4";
    if (!make_video(src)) return; // ffmpeg unavailable
    Wallpaper w = f.lib.import_file(src, "Tide Loop");
    LW_CHECK_EQ(w.project.type, std::string("video"));
    LW_CHECK_EQ(w.project.entry, std::string("video.mp4"));
    LW_CHECK_EQ(w.project.resolution, std::string("160x90"));
    LW_CHECK(w.thumbnail_path().has_value());
    LW_CHECK(fs::file_size(*w.thumbnail_path()) > 100);
}

LW_TEST(library_export_import_roundtrip) {
    LibFixture f;
    fs::path out = f.tmp.path / "out";
    fs::create_directories(out);
    fs::path exported = f.lib.export_package("demo-scene", out);
    LW_CHECK_EQ(exported.filename().string(), std::string("demo-scene.livewall"));
    LW_CHECK(fs::is_regular_file(exported));
    // fresh library -> original id kept
    fs::path builtin2 = f.tmp.path / "builtin2";
    fs::create_directories(builtin2);
    Library lib2(builtin2, f.tmp.path / "user2");
    Wallpaper w = lib2.import_package(exported);
    LW_CHECK_EQ(w.id, std::string("demo-scene"));
    LW_CHECK_EQ(w.project.type, std::string("scene"));
    LW_CHECK_EQ(w.project.settings.size(), std::size_t(1));
    LW_CHECK_EQ(w.project.settings[0].default_str, std::string("#00ffcc"));
    std::string scene_text;
    read_file(w.entry_path(), scene_text);
    LW_CHECK(scene_text.find("\"background\"") != std::string::npos);
    // second import gets unique id, title override works
    Wallpaper w2 = lib2.import_package(exported);
    LW_CHECK_EQ(w2.id, std::string("demo-scene-2"));
    Wallpaper w3 = lib2.import_package(exported, "Renamed");
    LW_CHECK_EQ(w3.project.title, std::string("Renamed"));
    LW_CHECK_EQ(staging_leftovers(f.tmp.path / "user2"), std::size_t(0));
    // exporting into a non-existing directory path treats it as directory
    fs::path newdir = f.tmp.path / "newdir";
    fs::path p = f.lib.export_package("demo-scene", newdir);
    LW_CHECK_EQ(p.filename().string(), std::string("demo-scene.livewall"));
    LW_CHECK_THROWS(f.lib.export_package("demo-scene", f.builtin / "demo-scene" / "x.livewall"));
    LW_CHECK_THROWS(f.lib.export_package("missing", out));
}

LW_TEST(library_package_without_thumbnail) {
    LibFixture f;
    fs::path zp = f.tmp.path / "nothumb.livewall";
    write_zip(zp, {
        {"project.json", R"({"id":"fresh","title":"Fresh","type":"scene","entry":"scene.json","thumbnail":"missing.png"})"},
        {"scene.json", kSceneJson},
    });
    Wallpaper w = f.lib.import_package(zp);
    LW_CHECK_EQ(w.id, std::string("fresh"));
    LW_CHECK(w.thumbnail_path().has_value());
    LW_CHECK_EQ(w.project.thumbnail, std::string("preview.png"));
}

LW_TEST(library_rejects_malicious_packages) {
    LibFixture f;
    std::string proj = R"({"id":"evil","title":"Evil","type":"scene","entry":"scene.json"})";
    std::string scene = kSceneJson;
    std::vector<std::pair<std::string, std::vector<ZipEntry>>> cases = {
        {"dotdot", {{"project.json", proj}, {"scene.json", scene}, {"../evil.txt", "pwned"}}},
        {"nested", {{"project.json", proj}, {"scene.json", scene}, {"assets/../../evil.txt", "pwned"}}},
        {"abs", {{"project.json", proj}, {"scene.json", scene}, {"/tmp/livewall-evil-abs.txt", "pwned"}}},
        {"backslash", {{"project.json", proj}, {"scene.json", scene}, {"..\\..\\evil.txt", "pwned"}}},
        {"missing_project", {{"scene.json", "{}"}}},
        {"bad_project", {{"project.json", "{oops"}, {"scene.json", "{}"}}},
        {"missing_entry", {{"project.json", proj}, {"other.json", "{}"}}},
        {"escaping_entry", {{"project.json", R"({"id":"e","title":"E","type":"scene","entry":"../x.json"})"}, {"scene.json", "{}"}}},
        {"duplicate", {{"project.json", proj}, {"scene.json", scene}, {"scene.json", "{}"}}},
        {"symlink", {{"project.json", proj}, {"scene.json", scene}, {"link", "/etc/passwd", AE_IFLNK}}},
    };
    for (const auto& [name, entries] : cases) {
        fs::path zp = f.tmp.path / (name + ".livewall");
        write_zip(zp, entries);
        bool threw = false;
        try {
            f.lib.import_package(zp);
        } catch (const Error&) {
            threw = true;
        }
        if (!threw) {
            std::printf("     case '%s' did not throw!\n", name.c_str());
        }
        LW_CHECK(threw);
        LW_CHECK(!fs::exists(f.tmp.path / "evil.txt"));
        LW_CHECK(!fs::exists(f.tmp.path / "user" / "evil.txt"));
        LW_CHECK(!fs::exists("/tmp/livewall-evil-abs.txt"));
    }
    LW_CHECK_EQ(staging_leftovers(f.user), std::size_t(0));
    LW_CHECK(f.lib.get("evil") == nullptr);
    fs::path notzip = f.tmp.path / "notzip.livewall";
    write_file_atomic(notzip, "not a zip");
    LW_CHECK_THROWS(f.lib.import_package(notzip));
}

LW_TEST(library_package_limits) {
    LibFixture f;
    std::size_t ob = Library::max_package_bytes(), ou = Library::max_package_uncompressed(), of = Library::max_package_files();
    std::string proj = R"({"id":"evil","title":"Evil","type":"scene","entry":"scene.json"})";
    fs::path zp = f.tmp.path / "big.livewall";
    write_zip(zp, {{"project.json", proj}, {"scene.json", kSceneJson}, {"assets/big.bin", std::string(5000, '0')}});
    Library::set_limits_for_tests(ob, 2000, of);
    LW_CHECK_THROWS(f.lib.import_package(zp));
    Library::set_limits_for_tests(ob, ou, 5);
    fs::path many = f.tmp.path / "many.livewall";
    write_zip(many, {{"project.json", proj}, {"scene.json", kSceneJson}, {"f1", "x"}, {"f2", "x"}, {"f3", "x"}, {"f4", "x"}});
    LW_CHECK_THROWS(f.lib.import_package(many));
    Library::set_limits_for_tests(50, ou, of);
    LW_CHECK_THROWS(f.lib.import_package(many));
    Library::set_limits_for_tests(ob, ou, of);
    LW_CHECK_EQ(staging_leftovers(f.user), std::size_t(0));
}

LW_TEST(library_remove_and_scene_saving) {
    LibFixture f;
    LW_CHECK_THROWS(f.lib.remove("demo-scene"));
    LW_CHECK_THROWS(f.lib.remove("nope"));
    fs::path img = f.tmp.path / "pic.png";
    make_png(img);
    Wallpaper w = f.lib.import_file(img);
    LW_CHECK(fs::is_directory(w.root));
    LW_CHECK(f.lib.remove(w.id));
    LW_CHECK(f.lib.get(w.id) == nullptr);
    LW_CHECK(!fs::exists(w.root));

    // save a valid scene with thumbnail bytes
    JDoc scene_doc(scene::new_scene_node());
    Wallpaper sw = f.lib.save_scene(scene_doc.dump(false), "My New Scene", "Tester", "edited", "\x89PNG fake");
    LW_CHECK_EQ(sw.project.type, std::string("scene"));
    LW_CHECK_EQ(sw.id, std::string("my-new-scene"));
    std::string png;
    read_file(sw.root / "preview.png", png);
    LW_CHECK_EQ(png, std::string("\x89PNG fake"));
    JsonNode* loaded = f.lib.load_scene_node(sw.id);
    JDoc ld(loaded);
    LW_CHECK_EQ(json_array_get_length(json_node_get_array(json_object_get_member(ld.obj(), "layers"))), guint(4));

    // missing image asset -> error, no leftovers
    std::string img_scene = R"({"version":1,"background":"#000000","layers":[{"id":"img","type":"image","src":"assets/cat.png","x":960,"y":540,"width":100,"height":100}]})";
    LW_CHECK_THROWS(f.lib.save_scene(img_scene, "Broken"));
    LW_CHECK(f.lib.get("broken") == nullptr);
    LW_CHECK_EQ(staging_leftovers(f.user), std::size_t(0));

    fs::path cat = f.tmp.path / "cat.png";
    make_png(cat);
    Wallpaper sw2 = f.lib.save_scene(img_scene, "Cat Scene", "You", "", "", {{"assets/cat.png", cat}});
    LW_CHECK(fs::is_regular_file(sw2.root / "assets" / "cat.png"));
    LW_CHECK(sw2.thumbnail_path().has_value());
    JsonNode* cscene = f.lib.load_scene_node(sw2.id);
    JDoc cd(cscene);
    JsonArray* la = json_node_get_array(json_object_get_member(cd.obj(), "layers"));
    LW_CHECK_EQ(jstr(json_node_get_object(json_array_get_element(la, 0)), "src"), std::string("assets/cat.png"));

    // Editor copies preserve wallpaper setting definitions (needed for "$accent" bindings).
    JDoc def_raw = JDoc::parse(R"({"key":"accent","type":"color","label":"Accent","default":"#a78bfa"})", "setting");
    SettingDef accent_def = validate_setting_def(def_raw.obj());
    Wallpaper sw3 = f.lib.save_scene(scene_doc.dump(false), "With Settings", "You", "", "", {}, {accent_def});
    LW_CHECK_EQ(sw3.project.settings.size(), std::size_t(1));
    LW_CHECK_EQ(sw3.project.settings[0].key, std::string("accent"));
    LW_CHECK_EQ(sw3.project.settings[0].default_str, std::string("#a78bfa"));
    JDoc pdoc = project_to_json(sw3.project);
    LW_CHECK_EQ(json_array_get_length(json_node_get_array(json_object_get_member(pdoc.obj(), "settings"))), guint(1));
}
