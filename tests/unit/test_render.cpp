#include "test_util.h"

#include "core/playlists.h"
#include "core/render.h"
#include "core/scenefmt.h"
#include "core/thumbnail.h"
#include "core/util.h"

#include <random>

using namespace lw;

namespace {

struct TempDir {
    fs::path path;
    TempDir() {
        path = fs::temp_directory_path() / ("lw-render-" + random_hex(6));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

Wallpaper make_wall(const fs::path& root, const std::string& project_json, const std::map<std::string, std::string>& files) {
    fs::create_directories(root);
    for (const auto& [rel, content] : files) {
        fs::create_directories((root / rel).parent_path());
        write_file_atomic(root / rel, content);
    }
    JDoc doc = JDoc::parse(project_json, "project");
    Wallpaper w;
    w.project = validate_project(doc.obj());
    w.id = w.project.id;
    w.root = root;
    return w;
}

} // namespace

LW_TEST(render_safe_json_and_scene_html) {
    std::string payload = R"({"x":"</script><script>alert(1)</script>&"})";
    std::string out = json_for_script(payload);
    LW_CHECK(out.find("</script>") == std::string::npos);
    LW_CHECK(out.find("<script>") == std::string::npos);
    LW_CHECK(out.find("\\u003c/script\\u003e") != std::string::npos);
    JDoc scene_doc(scene::new_scene_node());
    std::string scene = scene_doc.dump(false);
    // inject a script-closing text into the scene text layer then validate
    std::string evil = R"({"version":1,"background":"#000000","layers":[{"id":"t","type":"text","text":"</script><script>alert(1)</script>","x":960,"y":540}]})";
    std::string html = render::scene_html(evil, R"({"accent":"#00ff00","__fps":30})", "<b>Title</b>");
    LW_CHECK(html.find("&lt;b&gt;Title&lt;/b&gt;") != std::string::npos);
    LW_CHECK(html.find("</script><script>alert") == std::string::npos);
    LW_CHECK(html.find("\\u003c/script\\u003e") != std::string::npos);
    LW_CHECK(html.find("window.__LIVEWALL_SCENE__=") != std::string::npos);
    LW_CHECK(html.find("__livewallSetPaused") != std::string::npos);
    LW_CHECK(html.find("\"__fps\":30") != std::string::npos);
    LW_CHECK(html.find("window.__livewallErrors=[]") != std::string::npos);
    LW_CHECK_THROWS(render::scene_html(R"({"background":"nope","layers":[]})", "{}", "T"));
    std::string runtime_has_pause = render::runtime_js().find("__livewallSetPaused") != std::string::npos ? "y" : "n";
    LW_CHECK_EQ(runtime_has_pause, std::string("y"));
}

LW_TEST(render_video_image_bootstrap) {
    std::string v = render::video_html("file:///tmp/a%20b.mp4", true, "A & B");
    LW_CHECK(v.find("src=\"file:///tmp/a%20b.mp4\"") != std::string::npos);
    LW_CHECK(v.find("autoplay loop muted playsinline") != std::string::npos);
    LW_CHECK(v.find("A &amp; B") != std::string::npos);
    LW_CHECK(v.find("__livewallSetPaused") != std::string::npos);
    std::string v2 = render::video_html("file:///x.mp4", false);
    LW_CHECK(v2.find("autoplay loop playsinline") != std::string::npos);
    LW_CHECK(v2.find(" muted ") == std::string::npos);
    std::string img = render::image_html("file:///tmp/pic%201.png", "Pic");
    LW_CHECK(img.find("src=\"file:///tmp/pic%201.png\"") != std::string::npos);
    LW_CHECK(img.find("object-fit:cover") != std::string::npos);
    std::string boot = render::bootstrap_js(R"({"accent":"#ff0000","speed":2,"x":"</script>"})");
    LW_CHECK(boot.find("</script>") == std::string::npos);
    LW_CHECK(boot.find("LIVEWALL_SETTINGS") != std::string::npos);
    LW_CHECK(boot.find("livewall:pause") != std::string::npos);
}

LW_TEST(render_build_spec_all_types) {
    TempDir tmp;
    // scene
    JDoc scene_doc(scene::new_scene_node());
    std::string scene_json = scene_doc.dump(false);
    Wallpaper sw = make_wall(tmp.path / "scene",
                             R"({"id":"s1","title":"Scene One","type":"scene","entry":"scene.json","settings":[{"key":"accent","type":"color","default":"#123456"}]})",
                             {{"scene.json", scene_json}});
    auto sspec = render::build_spec(sw, {{"accent", std::string("#abcdef")}}, 30, true);
    LW_CHECK_EQ(sspec.kind, std::string("scene"));
    LW_CHECK_EQ(sspec.mode, std::string("html"));
    LW_CHECK(sspec.native_pause);
    LW_CHECK_EQ(sspec.base_uri, file_uri(fs::weakly_canonical(sw.root)) + "/");
    LW_CHECK(sspec.html.find("#abcdef") != std::string::npos);
    LW_CHECK(sspec.html.find("\"__fps\":30") != std::string::npos);
    auto sspec2 = render::build_spec(sw, {}, 60, true);
    LW_CHECK(sspec2.html.find("#123456") != std::string::npos);
    // video
    Wallpaper vw = make_wall(tmp.path / "v", R"({"id":"v","title":"Vid","type":"video","entry":"loop.mp4"})", {{"loop.mp4", "fake video"}});
    auto vspec = render::build_spec(vw, {}, 60, true);
    LW_CHECK_EQ(vspec.kind, std::string("video"));
    LW_CHECK(vspec.native_pause);
    LW_CHECK(vspec.html.find(file_uri(fs::weakly_canonical(vw.root / "loop.mp4"))) != std::string::npos);
    LW_CHECK(vspec.html.find(" muted ") != std::string::npos);
    auto vspec2 = render::build_spec(vw, {}, 60, false);
    LW_CHECK(vspec2.html.find(" muted ") == std::string::npos);
    // image
    Wallpaper iw = make_wall(tmp.path / "i", R"({"id":"i","title":"Img","type":"image","entry":"cat.gif"})", {{"cat.gif", "GIF89a"}});
    auto ispec = render::build_spec(iw, {}, 60, true);
    LW_CHECK_EQ(ispec.kind, std::string("image"));
    LW_CHECK(ispec.html.find(file_uri(fs::weakly_canonical(iw.root / "cat.gif"))) != std::string::npos);
    // web
    Wallpaper ww = make_wall(tmp.path / "w",
                             R"({"id":"w","title":"Web","type":"web","entry":"index.html","settings":[{"key":"speed","type":"range","min":0,"max":5,"default":1}]})",
                             {{"index.html", "<h1>Hello</h1>"}});
    auto wspec = render::build_spec(ww, {{"speed", 3.0}}, 15, true);
    LW_CHECK_EQ(wspec.kind, std::string("web"));
    LW_CHECK_EQ(wspec.mode, std::string("uri"));
    LW_CHECK(!wspec.native_pause);
    LW_CHECK_EQ(wspec.uri, file_uri(fs::weakly_canonical(ww.root / "index.html")));
    LW_CHECK(wspec.bootstrap_js.find("\"speed\":3") != std::string::npos);
    LW_CHECK(wspec.bootstrap_js.find("\"__fps\":15") != std::string::npos);
    // missing entry and invalid scene
    Wallpaper bad = make_wall(tmp.path / "m", R"({"id":"m","title":"M","type":"video","entry":"missing.mp4"})", {});
    LW_CHECK_THROWS(render::build_spec(bad, {}, 60, true));
    Wallpaper b1 = make_wall(tmp.path / "b1", R"({"id":"b1","title":"B","type":"scene","entry":"scene.json"})", {{"scene.json", "{nope"}});
    LW_CHECK_THROWS(render::build_spec(b1, {}, 60, true));
    Wallpaper b2 = make_wall(tmp.path / "b2", R"({"id":"b2","title":"B","type":"scene","entry":"scene.json"})", {{"scene.json", R"({"layers":5})"}});
    LW_CHECK_THROWS(render::build_spec(b2, {}, 60, true));
    // scene_spec fast editor path
    auto es = render::scene_spec(R"({"version":1,"background":"#123456","layers":[]})", nullptr, "file:///tmp/", 24, "Ed", false);
    LW_CHECK_EQ(es.kind, std::string("scene"));
    LW_CHECK(es.html.find("#123456") != std::string::npos);
    LW_CHECK(es.html.find("\"__fps\":24") != std::string::npos);
}

LW_TEST(playlist_rotation) {
    Playlist p{"mix", "Mix", {"a", "b", "c"}, 10.0, false};
    std::set<std::string> avail = {"a", "b", "c", "x"};
    LW_CHECK_EQ(playlist::pick_next(p, "a", avail), std::string("b"));
    LW_CHECK_EQ(playlist::pick_next(p, "b", avail), std::string("c"));
    LW_CHECK_EQ(playlist::pick_next(p, "c", avail), std::string("a"));
    LW_CHECK_EQ(playlist::pick_next(p, "unknown", avail, 1), std::string("a"));
    LW_CHECK_EQ(playlist::pick_next(p, "a", avail, -1), std::string("c"));
    LW_CHECK_EQ(playlist::pick_next(p, "b", avail, -1), std::string("a"));
    LW_CHECK_EQ(playlist::pick_next(p, "unknown", avail, -1), std::string("c"));
    // missing items are filtered
    std::set<std::string> partial = {"a", "c"};
    auto items = playlist::existing_items(p, partial);
    LW_CHECK_EQ(items.size(), std::size_t(2));
    LW_CHECK_EQ(playlist::pick_next(p, "a", partial), std::string("c"));
    LW_CHECK_EQ(playlist::pick_next(p, "c", partial), std::string("a"));
    // nothing available
    std::set<std::string> none;
    LW_CHECK_EQ(playlist::pick_next(p, "a", none), std::string(""));
    // single item stays
    Playlist one{"one", "One", {"a"}, 10.0, true};
    LW_CHECK_EQ(playlist::pick_next(one, "a", avail), std::string("a"));
    // shuffle avoids immediate repeats
    Playlist sh{"sh", "Shuffle", {"a", "b", "c", "d"}, 10.0, true};
    std::mt19937_64 rng(12345);
    std::string cur = "a";
    int changes = 0;
    for (int i = 0; i < 200; ++i) {
        std::string nxt = playlist::pick_next(sh, cur, avail, 1, &rng);
        LW_CHECK(nxt != cur);
        LW_CHECK(avail.count(nxt) == 1);
        if (nxt != "a") ++changes;
        cur = nxt;
    }
    LW_CHECK(changes > 50);
    // shuffle with only 2 available still avoids repeat
    std::set<std::string> two = {"a", "b"};
    for (int i = 0; i < 20; ++i) {
        std::string nxt = playlist::pick_next(sh, "a", two, 1, &rng);
        LW_CHECK_EQ(nxt, std::string("b"));
    }
}
