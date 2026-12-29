#include "test_util.h"

#include "core/json_util.h"
#include "core/models.h"
#include "core/paths.h"
#include "core/scenefmt.h"
#include "core/state.h"
#include "core/util.h"

#include <cstdlib>
#include <fstream>
#include <map>

using namespace lw;

namespace {

struct TempDir {
    fs::path path;
    TempDir() {
        path = fs::temp_directory_path() / ("lw-test-" + random_hex(6));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

JDoc parse(const std::string& s) { return JDoc::parse(s, "test"); }

} // namespace

LW_TEST(util_basics) {
    LW_CHECK_EQ(slugify("Hello, World!  2026"), std::string("hello-world-2026"));
    LW_CHECK_EQ(slugify("###"), std::string("wallpaper"));
    LW_CHECK_EQ(trim("  hi \n"), std::string("hi"));
    LW_CHECK_EQ(to_lower("AbC"), std::string("abc"));
    LW_CHECK(valid_id("aurora-drift"));
    LW_CHECK(!valid_id("Aurora"));
    LW_CHECK(!valid_id("../x"));
    LW_CHECK(!valid_id(""));
    std::unordered_set<std::string> used = {"aurora", "aurora-2"};
    LW_CHECK_EQ(unique_id("aurora", used), std::string("aurora-3"));
    LW_CHECK(!path_within("/tmp/a", "/tmp/a/../b"));
    LW_CHECK(path_within("/tmp/a", "/tmp/a/b/c"));
    LW_CHECK_EQ(base64_encode("Man"), std::string("TWFu"));
    LW_CHECK_EQ(base64_encode("Ma"), std::string("TWE="));
    LW_CHECK_EQ(base64_encode("M"), std::string("TQ=="));
    LW_CHECK_EQ(html_escape("<a & \"b\">"), std::string("&lt;a &amp; &quot;b&quot;&gt;"));
    LW_CHECK_EQ(file_uri("/tmp/a b.mp4"), std::string("file:///tmp/a%20b.mp4"));
}

LW_TEST(paths_env_overrides) {
    ::setenv("LIVEWALL_CONFIG_DIR", "/tmp/lw-cfg-test", 1);
    ::setenv("LIVEWALL_DATA_DIR", "/tmp/lw-data-test", 1);
    ::setenv("LIVEWALL_SOCKET", "/tmp/lw-test.sock", 1);
    LW_CHECK_EQ(paths::config_dir().string(), std::string("/tmp/lw-cfg-test"));
    LW_CHECK_EQ(paths::user_wallpapers_dir().string(), std::string("/tmp/lw-data-test/wallpapers"));
    LW_CHECK_EQ(paths::socket_path().string(), std::string("/tmp/lw-test.sock"));
    ::unsetenv("LIVEWALL_CONFIG_DIR");
    ::unsetenv("LIVEWALL_DATA_DIR");
    ::unsetenv("LIVEWALL_SOCKET");
}

LW_TEST(json_helpers) {
    JDoc doc = parse(R"({"a":"x","n":5,"d":2.5,"b":true,"arr":[1,2],"tags":["t1","t2"],"obj":{"k":"v"}})");
    JsonObject* o = doc.obj();
    LW_CHECK_EQ(jstr(o, "a"), std::string("x"));
    LW_CHECK_EQ(jstr(o, "missing", "def"), std::string("def"));
    LW_CHECK_EQ(jint(o, "n"), int64_t(5));
    LW_CHECK_EQ(jdouble(o, "d"), 2.5);
    LW_CHECK_EQ(jbool(o, "b", false), true);
    LW_CHECK_EQ(jstr_array(o, "tags").size(), std::size_t(2));
    LW_CHECK(jarr(o, "arr") != nullptr);
    LW_CHECK(jobj(o, "obj") != nullptr);
    LW_CHECK(jarr(o, "obj") == nullptr);
}

LW_TEST(json_parse_rejects_garbage) {
    LW_CHECK_THROWS(parse("{nope"));
    LW_CHECK_THROWS(parse("[1,2,3]").obj());
    JDoc d = JDoc::object();
    j_set_string(d.obj(), "s", "v");
    j_set_int(d.obj(), "i", 3);
    j_set_bool(d.obj(), "b", true);
    j_set_node(d.obj(), "arr", jn_str_array({"a", "b"}));
    JDoc rt = JDoc::parse(d.dump(true), "roundtrip");
    LW_CHECK_EQ(jstr(rt.obj(), "s"), std::string("v"));
    LW_CHECK_EQ(jint(rt.obj(), "i"), int64_t(3));
    LW_CHECK_EQ(jbool(rt.obj(), "b"), true);
    LW_CHECK_EQ(jstr_array(rt.obj(), "arr").size(), std::size_t(2));
}

LW_TEST(settings_validation) {
    Settings d = default_settings();
    LW_CHECK_EQ(d.pause_mode, std::string("fullscreen"));
    LW_CHECK_EQ(d.fps_limit, 60);
    LW_CHECK(d.desktop_icons);
    JDoc raw = parse(R"({"pause_mode":"any","pause_action":"stop","screensaver_enabled":true,"screensaver_timeout":60,"hardware_acceleration":false,"mute_video":false,"fps_limit":30,"screensaver_playlist":"screensaver","desktop_icons":false,"junk":1})");
    Settings s = normalize_settings(raw.obj());
    LW_CHECK_EQ(s.pause_mode, std::string("any"));
    LW_CHECK_EQ(s.pause_action, std::string("stop"));
    LW_CHECK(s.screensaver_enabled);
    LW_CHECK_EQ(s.screensaver_timeout, 60);
    LW_CHECK(!s.hardware_acceleration);
    LW_CHECK_EQ(s.fps_limit, 30);
    LW_CHECK(!s.desktop_icons);
    JDoc om = settings_to_json(s);
    LW_CHECK_EQ(jbool(om.obj(), "desktop_icons", true), false);
    JDoc bad = parse(R"({"pause_mode":"x","pause_action":"nuke","screensaver_timeout":2,"fps_limit":47,"screensaver_enabled":"yes","screensaver_playlist":"Bad Id","desktop_icons":"no"})");
    Settings b = normalize_settings(bad.obj());
    LW_CHECK_EQ(b.pause_mode, std::string("fullscreen"));
    LW_CHECK_EQ(b.pause_action, std::string("pause"));
    LW_CHECK_EQ(b.screensaver_timeout, 300);
    LW_CHECK_EQ(b.fps_limit, 60);
    LW_CHECK_EQ(b.screensaver_playlist, std::string("screensaver"));
    LW_CHECK(b.desktop_icons);
    JDoc emptybl = parse(R"({"screensaver_playlist":""})");
    LW_CHECK_EQ(normalize_settings(emptybl.obj()).screensaver_playlist, std::string(""));
}

LW_TEST(setting_defs) {
    JDoc raw = parse(R"([
      {"key":"accent","type":"color","label":"Accent","default":"#AABBCC"},
      {"key":"speed","type":"range","min":0.2,"max":3,"step":0.1,"default":9},
      {"key":"shuffle","type":"bool","default":true},
      {"key":"mode","type":"select","options":["Soft",{"value":"hard","label":"Hard"}],"default":"hard"},
      {"key":"caption","type":"text","default":"hi","max_length":12}
    ])");
    auto defs = validate_settings_defs(raw.arr());
    LW_CHECK_EQ(defs.size(), std::size_t(5));
    LW_CHECK_EQ(defs[0].default_str, std::string("#aabbcc"));
    LW_CHECK_EQ(defs[1].default_num, 3.0);
    LW_CHECK(defs[2].default_bool);
    LW_CHECK_EQ(defs[3].default_str, std::string("hard"));
    std::map<std::string, SettingValue> vals = {
        {"accent", std::string("nope")}, {"speed", -5.0}, {"shuffle", false}, {"mode", std::string("missing")}, {"caption", std::string(50, 'x')}};
    auto norm = normalize_wallpaper_settings(defs, vals);
    LW_CHECK_EQ(std::get<std::string>(norm["accent"]), std::string("#aabbcc"));
    LW_CHECK_EQ(std::get<double>(norm["speed"]), 0.2);
    LW_CHECK_EQ(std::get<bool>(norm["shuffle"]), false);
    LW_CHECK_EQ(std::get<std::string>(norm["mode"]), std::string("hard"));
    LW_CHECK_EQ(std::get<std::string>(norm["caption"]).size(), std::size_t(12));
    // defaults when nothing stored
    auto d = normalize_wallpaper_settings(defs, {});
    LW_CHECK_EQ(std::get<double>(d["speed"]), 3.0);
    LW_CHECK_EQ(std::get<bool>(d["shuffle"]), true);
    // invalid defs throw
    for (const char* bad : {
             R"([{"key":"-bad","type":"bool"}])",
             R"([{"key":"x","type":"wat"}])",
             R"([{"key":"c","type":"color","default":"red"}])",
             R"([{"key":"r","type":"range","min":5,"max":1}])",
             R"([{"key":"r","type":"range","min":0,"max":1,"step":0}])",
             R"([{"key":"s","type":"select","options":[]}])",
             R"([{"key":"s","type":"select","options":["a","a"]}])",
             R"([{"key":"s","type":"select","options":["a"],"default":"b"}])",
             R"([{"key":"b","type":"bool","default":"yes"}])",
             R"([{"key":"d","type":"bool"},{"key":"d","type":"bool"}])",
         }) {
        JDoc b = parse(bad);
        LW_CHECK_THROWS(validate_settings_defs(b.arr()));
    }
}

LW_TEST(project_validation) {
    JDoc ok = parse(R"({"id":"my-wallpaper","title":"  My Wallpaper ","type":"scene","entry":"scene.json","thumbnail":"preview.png","description":" d ","tags":["a","a"," b ",5],"settings":[{"key":"accent","type":"color","default":"#112233"}],"resolution":"2560x1440","extra":1})");
    Project p = validate_project(ok.obj());
    LW_CHECK_EQ(p.title, std::string("My Wallpaper"));
    LW_CHECK_EQ(p.author, std::string("Unknown"));
    LW_CHECK_EQ(p.description, std::string("d"));
    LW_CHECK_EQ(p.tags.size(), std::size_t(2));
    LW_CHECK_EQ(p.settings.size(), std::size_t(1));
    LW_CHECK_EQ(p.resolution, std::string("2560x1440"));
    for (const char* bad : {
             R"({"id":"Bad ID","title":"T","type":"scene","entry":"scene.json"})",
             R"({"id":"ok","title":"T","type":"application","entry":"scene.json"})",
             R"({"id":"ok","title":"T","type":"scene","entry":"../x"})",
             R"({"id":"ok","title":"T","type":"scene","entry":"scene.json","thumbnail":"/abs"})",
             R"({"id":"ok","title":"","type":"scene","entry":"scene.json"})",
             R"({"id":"ok","title":"T","type":"scene","entry":"scene.json","description":5})",
             R"({"id":"ok","title":"T","type":"scene","entry":"scene.json","tags":"nope"})",
             R"({"id":"ok","title":"T","type":"scene","entry":"scene.json","version":0})",
             R"({"id":"ok","title":"T","type":"scene","entry":"scene.json","resolution":"huge"})",
             R"({"id":"ok","title":"T","type":"scene","entry":"scene.json","settings":"nope"})",
         }) {
        JDoc b = parse(bad);
        LW_CHECK_THROWS(validate_project(b.obj()));
    }
    JDoc noid = parse(R"({"title":"T","type":"scene","entry":"scene.json"})");
    LW_CHECK_THROWS(validate_project(noid.obj()));
    Project p2 = validate_project(noid.obj(), false);
    LW_CHECK(p2.id.empty());
    // project roundtrip preserves fields
    JDoc rt = project_to_json(p);
    Project p3 = validate_project(rt.obj());
    LW_CHECK_EQ(p3.tags.size(), std::size_t(2));
    LW_CHECK_EQ(p3.settings[0].key, std::string("accent"));
    LW_CHECK_EQ(p3.resolution, p.resolution);
}

LW_TEST(playlist_and_state) {
    JDoc raw = parse(R"({"id":"mix","name":" Mix ","items":["a","a","bad id",3,"b"],"interval":15,"shuffle":true})");
    Playlist p = validate_playlist(raw.obj());
    LW_CHECK_EQ(p.name, std::string("Mix"));
    LW_CHECK_EQ(p.items.size(), std::size_t(2));
    LW_CHECK_EQ(p.interval, 15.0);
    LW_CHECK(p.shuffle);
    for (const char* bad : {
             R"({"id":"Bad","name":"x"})", R"({"id":"ok","name":""})", R"({"id":"ok","name":"x","items":"nope"})",
             R"({"id":"ok","name":"x","interval":0})", R"({"id":"ok","name":"x","interval":999999})",
             R"({"id":"ok","name":"x","shuffle":"yes"})"}) {
        JDoc b = parse(bad);
        LW_CHECK_THROWS(validate_playlist(b.obj()));
    }
    JDoc st_raw = parse(R"({
      "assignments":{"DVI-I-1":"aurora-drift","HDMI-1":{"wallpaper":"matrix-rain","playlist":"default"},"bad":{"wallpaper":"BAD ID"}},
      "playlists":[{"id":"default","name":"Default","items":["aurora-drift"]},{"id":"default","name":"dup"},{"id":"BAD"}],
      "wallpaper_settings":{"aurora-drift":{"accent":"#00ff00","bad key":1,"obj":{"x":1}},"BAD":{"x":1}}
    })");
    State st = normalize_state(st_raw.obj());
    LW_CHECK_EQ(st.assignments.size(), std::size_t(2));
    LW_CHECK(st.assignments["DVI-I-1"].wallpaper && *st.assignments["DVI-I-1"].wallpaper == "aurora-drift");
    LW_CHECK(!st.assignments["DVI-I-1"].playlist);
    LW_CHECK(st.assignments["HDMI-1"].playlist && *st.assignments["HDMI-1"].playlist == "default");
    LW_CHECK_EQ(st.playlists.size(), std::size_t(1));
    LW_CHECK_EQ(st.playlists[0].id, std::string("default"));
    LW_CHECK_EQ(st.wallpaper_settings.size(), std::size_t(1));
    LW_CHECK_EQ(std::get<std::string>(st.wallpaper_settings["aurora-drift"]["accent"]), std::string("#00ff00"));
    LW_CHECK_EQ(st.wallpaper_settings["aurora-drift"].size(), std::size_t(1));
    State seeded = normalize_state(nullptr);
    LW_CHECK_EQ(seeded.playlists.size(), std::size_t(2));
    // roundtrip
    JDoc out = state_to_json(st);
    State st2 = normalize_state(JDoc::parse(out.dump(), "rt").obj());
    LW_CHECK_EQ(st2.playlists.size(), std::size_t(1));
    LW_CHECK_EQ(st2.assignments.size(), std::size_t(2));
}

LW_TEST(state_store_persistence) {
    TempDir tmp;
    ::setenv("LIVEWALL_CONFIG_DIR", tmp.path.c_str(), 1);
    {
        Store s;
        LW_CHECK(fs::exists(s.state_path));
        LW_CHECK_EQ(s.playlists().size(), std::size_t(2));
        JDoc upd = parse(R"({"pause_mode":"never","pause_action":"stop","screensaver_timeout":45,"mute_video":false,"desktop_icons":false})");
        s.update_settings(upd.obj());
        s.set_assignment("DVI-I-1", std::string("aurora-drift"), std::nullopt);
        SettingValue green = std::string("#00ffaa");
        s.set_wallpaper_setting("aurora-drift", "accent", green);
        JDoc pl = parse(R"({"id":"mine","name":"Mine","items":["aurora-drift","matrix-rain"],"interval":12,"shuffle":true})");
        s.upsert_playlist(pl.obj());
    }
    {
        Store s;
        LW_CHECK_EQ(s.settings.pause_mode, std::string("never"));
        LW_CHECK_EQ(s.settings.pause_action, std::string("stop"));
        LW_CHECK_EQ(s.settings.screensaver_timeout, 45);
        LW_CHECK(!s.settings.mute_video);
        LW_CHECK(!s.settings.desktop_icons);
        auto a = s.get_assignment("DVI-I-1");
        LW_CHECK(a.wallpaper && *a.wallpaper == "aurora-drift");
        LW_CHECK_EQ(s.stored_wallpaper_settings("aurora-drift").size(), std::size_t(1));
        LW_CHECK(s.get_playlist("mine") != nullptr);
        LW_CHECK(s.get_playlist("missing") == nullptr);
    }
    ::unsetenv("LIVEWALL_CONFIG_DIR");
}

LW_TEST(state_store_playlist_delete_and_corrupt) {
    TempDir tmp;
    ::setenv("LIVEWALL_CONFIG_DIR", tmp.path.c_str(), 1);
    Store s;
    s.set_assignment("M1", std::string("aurora-drift"), std::string("screensaver"));
    s.settings.screensaver_playlist = "screensaver";
    s.save_settings();
    LW_CHECK(s.delete_playlist("screensaver"));
    LW_CHECK(!s.delete_playlist("screensaver"));
    LW_CHECK(!s.get_assignment("M1").playlist);
    LW_CHECK(s.settings.screensaver_playlist.empty());
    std::ofstream(tmp.path / "state.json") << "{not json";
    std::ofstream(tmp.path / "settings.json") << "[1,2,3]";
    Store s2;
    LW_CHECK_EQ(s2.settings.pause_mode, std::string("fullscreen"));
    LW_CHECK_EQ(s2.playlists().size(), std::size_t(2));
    bool state_backup = false, settings_backup = false;
    for (const auto& e : fs::directory_iterator(tmp.path)) {
        if (starts_with(e.path().filename().string(), "state.json.corrupt-")) state_backup = true;
        if (starts_with(e.path().filename().string(), "settings.json.corrupt-")) settings_backup = true;
    }
    LW_CHECK(state_backup);
    LW_CHECK(settings_backup);
    ::unsetenv("LIVEWALL_CONFIG_DIR");
}

LW_TEST(scene_validation_and_defaults) {
    JDoc raw = JDoc::parse(scene::scene_to_string(scene::new_scene_node(), true), "scene");
    LW_CHECK_EQ(json_array_get_length(json_node_get_array(json_object_get_member(raw.obj(), "layers"))), guint(4));
    JsonNode* out = scene::validate_scene_node(raw.obj());
    JsonObject* o = json_node_get_object(out);
    LW_CHECK_EQ(jstr(o, "background"), std::string("#0b1026"));
    json_node_unref(out);
    for (const char* bad : {
             R"("nope")", R"({"background":"red","layers":[]})", R"({"background":"#000","layers":"x"})",
             R"({"background":"#000","layers":[{"type":"video","id":"x"}]})",
             R"({"background":"#000","layers":[{"type":"image","id":"x","src":"../escape.png"}]})",
             R"({"background":"#000","layers":[{"type":"shape","id":"x","shape":"hexagon"}]})",
             R"({"background":"#000","layers":[{"type":"text","id":"x","color":"red"}]})",
             R"({"background":"#000","layers":[{"type":"text","id":"x"},{"type":"text","id":"x"}]})",
             R"({"background":"#000","layers":[{"type":"text","id":"../bad"}]})",
             R"({"background":"#000","layers":[{"type":"shape","id":"x","gradient":["#fff"]}]})",
         }) {
        LW_CHECK_THROWS(scene::validate_scene_json(bad));
    }
    // dynamic refs and clamping
    JsonNode* dyn = scene::validate_scene_json(R"({"background":"$bg","layers":[
        {"id":"a","type":"shape","shape":"circle","color":"$accent","opacity":5,"animation":{"type":"spin","amount":"$spin","speed":2}},
        {"id":"p","type":"particles","colors":["$a","#ffffff"],"seed":12,"width":600,"height":400,"blur":500,"count":99999}
    ]})");
    JsonObject* d = json_node_get_object(dyn);
    JsonArray* la = json_node_get_array(json_object_get_member(d, "layers"));
    JsonObject* a = json_node_get_object(json_array_get_element(la, 0));
    JsonObject* p = json_node_get_object(json_array_get_element(la, 1));
    LW_CHECK_EQ(jstr(a, "color"), std::string("$accent"));
    LW_CHECK_EQ(jdouble(a, "opacity"), 1.0);
    LW_CHECK_EQ(jstr(jobj(a, "animation"), "amount"), std::string("$spin"));
    LW_CHECK_EQ(jdouble(p, "width"), 600.0);
    LW_CHECK_EQ(jdouble(p, "blur"), 200.0);
    LW_CHECK_EQ(jint(p, "count"), int64_t(2000));
    json_node_unref(dyn);
    for (const char* t : {"image", "text", "shape", "particles", "clock"}) {
        JsonNode* l = scene::new_layer_node(t, 2);
        JsonObject* lo = json_node_get_object(l);
        LW_CHECK_EQ(jstr(lo, "id"), std::string(t) + "-3");
        LW_CHECK_EQ(jbool(lo, "visible", false), true);
        json_node_unref(l);
    }
}
