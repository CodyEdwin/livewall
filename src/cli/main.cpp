// LiveWall command line client, engine launcher and daemon entry point.
#include "core/ipc.h"
#include "core/json_util.h"
#include "core/library.h"
#include "core/paths.h"
#include "core/state.h"
#include "core/util.h"
#include "engine/daemon.h"
#include "ui/app.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#ifndef LIVEWALL_VERSION
#define LIVEWALL_VERSION "0.0.0"
#endif

using namespace lw;

namespace {

std::string g_exe;

std::string self_exe() {
    if (!g_exe.empty()) return g_exe;
    char buf[4096];
    ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        g_exe = buf;
    }
    return g_exe;
}

void print_help() {
    std::printf(
        "LiveWall %s - live desktop wallpapers for Linux/X11\n\n"
        "Usage: livewall <command> [options]\n\n"
        "  ui                         Open the wallpaper browser (starts the engine if needed)\n"
        "  status                     Print engine state as JSON\n"
        "  list [--type TYPE] [QUERY] List installed wallpapers as JSON\n"
        "  apply <id> [--monitor M]   Apply a wallpaper (M = monitor id or 'all')\n"
        "  next [--monitor M]         Next wallpaper / playlist item\n"
        "  prev [--monitor M]         Previous wallpaper / playlist item\n"
        "  pause | resume             Pause or resume all wallpapers\n"
        "  screensaver [on|off|toggle] Enter or leave screensaver mode\n"
        "  import <path> [--title T]  Import video/image/GIF/HTML/folder/.livewall\n"
        "  export <id> <dest>         Export a wallpaper as a .livewall package\n"
        "  remove <id>                Delete a user wallpaper\n"
        "  playlist list|show|create|set|delete|play ...\n"
        "  setting get | setting set <key> <value>\n"
        "  set-wallpaper-setting <id> <key> <value>\n"
        "  scene save --title T --scene FILE [--thumbnail FILE] [--asset rel=path]\n"
        "  autostart enable|disable|status\n"
        "  quit                       Stop the running engine\n"
        "  run [--layout FILE]        Run the engine daemon in the foreground\n"
        "  version                    Print version\n",
        LIVEWALL_VERSION);
}

int ipc_call(const std::string& request, JDoc* out_doc = nullptr, bool print = true) {
    std::string reply, err;
    if (!ipc::request(paths::socket_path(), request, reply, err, 10000)) {
        std::fprintf(stderr, "livewall: %s\n", err.c_str());
        return 1;
    }
    try {
        JDoc doc = JDoc::parse(reply, "engine reply");
        bool ok = jbool(doc.obj(), "ok", false);
        if (print) std::printf("%s\n", doc.dump(true).c_str());
        if (out_doc) *out_doc = std::move(doc);
        if (!ok) {
            std::fprintf(stderr, "livewall: %s\n", jstr(doc.obj(), "error", "request failed").c_str());
            return 1;
        }
        return 0;
    } catch (const std::exception& exc) {
        std::fprintf(stderr, "livewall: invalid engine reply: %s\n", exc.what());
        return 1;
    }
}

int ensure_engine() {
    if (ipc::ping(paths::socket_path(), nullptr, 500)) return 0;
    if (std::getenv("LIVEWALL_NO_AUTOSPAWN")) {
        std::fprintf(stderr, "livewall: engine is not running\n");
        return 1;
    }
    std::string exe = self_exe();
    if (exe.empty()) {
        std::fprintf(stderr, "livewall: cannot determine executable path\n");
        return 1;
    }
    std::error_code ec;
    fs::create_directories(paths::config_dir(), ec);
    fs::path log = paths::log_path();
    if (!log.parent_path().empty()) fs::create_directories(log.parent_path(), ec);
    pid_t pid = ::fork();
    if (pid < 0) {
        std::fprintf(stderr, "livewall: fork failed: %s\n", std::strerror(errno));
        return 1;
    }
    if (pid == 0) {
        ::setsid();
        int fd = ::open(log.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd >= 0) {
            ::dup2(fd, STDOUT_FILENO);
            ::dup2(fd, STDERR_FILENO);
            if (fd > 2) ::close(fd);
        }
        int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            if (devnull > 2) ::close(devnull);
        }
        ::execl(exe.c_str(), exe.c_str(), "_daemon", static_cast<char*>(nullptr));
        ::_exit(127);
    }
    for (int i = 0; i < 80; ++i) {
        if (ipc::ping(paths::socket_path(), nullptr, 250)) return 0;
        int status = 0;
        pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid && !ipc::ping(paths::socket_path(), nullptr, 250)) {
            // Another instance may have won a race; re-check once.
            break;
        }
        ::usleep(100000);
    }
    if (ipc::ping(paths::socket_path(), nullptr, 500)) return 0;
    std::fprintf(stderr, "livewall: engine did not start; see %s\n", log.c_str());
    return 1;
}

bool parse_bool_value(const std::string& s, bool& out) {
    std::string v = to_lower(s);
    if (v == "true" || v == "1" || v == "yes" || v == "on") { out = true; return true; }
    if (v == "false" || v == "0" || v == "no" || v == "off") { out = false; return true; }
    return false;
}

std::string value_to_json(const std::string& raw) {
    bool b = false;
    if (parse_bool_value(raw, b)) return b ? "true" : "false";
    char* end = nullptr;
    errno = 0;
    double d = std::strtod(raw.c_str(), &end);
    (void)d;
    if (end && *end == '\0' && end != raw.c_str() && errno == 0) return raw;
    return json_string_escape(raw);
}

int cmd_list(const std::vector<std::string>& args) {
    std::string type, query;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--type" && i + 1 < args.size()) type = args[++i];
        else if (args[i] == "--json") continue;
        else query = args[i];
    }
    Library lib;
    JDoc out = JDoc::array();
    JsonArray* arr = out.arr();
    for (const Wallpaper* w : lib.list(type, query)) {
        JsonNode* n = project_to_json(w->project).release();
        j_set_bool(json_node_get_object(n), "builtin", w->builtin);
        j_arr_add_node(arr, n);
    }
    std::printf("%s\n", out.dump(true).c_str());
    return 0;
}

JDoc fetch_playlists() {
    JDoc doc;
    if (ipc_call("{\"cmd\":\"playlists\"}", &doc, false) != 0) throw Error("cannot fetch playlists");
    return doc;
}

JDoc find_playlist(JsonArray* arr, const std::string& id, bool* found) {
    *found = false;
    JDoc empty = JDoc::object();
    if (!arr) return empty;
    for (guint i = 0; i < json_array_get_length(arr); ++i) {
        JsonNode* n = json_array_get_element(arr, i);
        if (n && JSON_NODE_HOLDS_OBJECT(n) && jstr(json_node_get_object(n), "id") == id) {
            *found = true;
            return JDoc::copy_of(n);
        }
    }
    return empty;
}

int cmd_playlist(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::fprintf(stderr, "usage: livewall playlist list|show|create|set|delete|play ...\n");
        return 2;
    }
    const std::string& sub = args[0];
    if (sub == "list") {
        return ipc_call("{\"cmd\":\"playlists\"}");
    }
    if (sub == "show" || sub == "delete" || sub == "play") {
        if (args.size() < 2) {
            std::fprintf(stderr, "livewall playlist %s needs a playlist id\n", sub.c_str());
            return 2;
        }
        std::string id = args[1];
        if (sub == "show") {
            JDoc pls = fetch_playlists();
            JsonNode* pn = json_object_get_member(pls.obj(), "playlists");
            JsonArray* arr = (pn && JSON_NODE_HOLDS_ARRAY(pn)) ? json_node_get_array(pn) : nullptr;
            bool found = false;
            JDoc pl = find_playlist(arr, id, &found);
            if (!found) {
                std::fprintf(stderr, "livewall: unknown playlist: %s\n", id.c_str());
                return 1;
            }
            std::printf("%s\n", pl.dump(true).c_str());
            return 0;
        }
        if (sub == "delete") return ipc_call(ipc::make_request("playlist_delete", "\"id\":" + json_string_escape(id)));
        std::string monitor;
        for (std::size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--monitor" && i + 1 < args.size()) monitor = args[++i];
        }
        std::string extra = "\"id\":" + json_string_escape(id);
        if (!monitor.empty()) extra += ",\"monitor\":" + json_string_escape(monitor);
        return ipc_call(ipc::make_request("play_playlist", extra));
    }
    if (sub == "create" || sub == "set") {
        if (args.size() < 3) {
            std::fprintf(stderr, "usage: livewall playlist %s <id> <name> [--interval N] [--shuffle] [--items a,b]\n", sub.c_str());
            return 2;
        }
        std::string id = args[1], name = args[2];
        double interval = 30.0;
        bool shuffle = false, have_interval = false, have_shuffle = false, have_items = false;
        std::vector<std::string> items;
        for (std::size_t i = 3; i < args.size(); ++i) {
            if (args[i] == "--interval" && i + 1 < args.size()) { interval = std::atof(args[++i].c_str()); have_interval = true; }
            else if (args[i] == "--shuffle") { shuffle = true; have_shuffle = true; }
            else if (args[i] == "--no-shuffle") { shuffle = false; have_shuffle = true; }
            else if (args[i] == "--items" && i + 1 < args.size()) {
                items.clear();
                for (const auto& s : split(args[++i], ',')) if (!trim(s).empty()) items.push_back(trim(s));
                have_items = true;
            }
        }
        try {
            JDoc pls = fetch_playlists();
            JsonNode* pn = json_object_get_member(pls.obj(), "playlists");
            JsonArray* arr = (pn && JSON_NODE_HOLDS_ARRAY(pn)) ? json_node_get_array(pn) : nullptr;
            bool found = false;
            JDoc existing = find_playlist(arr, id, &found);
            if (sub == "create" && found) throw Error("playlist already exists: " + id);
            if (sub == "set" && !found) throw Error("unknown playlist: " + id);
            JDoc pl = JDoc::object();
            if (found) pl = std::move(existing);
            else {
                j_set_string(pl.obj(), "id", id);
                j_set_string(pl.obj(), "name", name);
                j_set_node(pl.obj(), "items", jn_str_array({}));
                j_set_int(pl.obj(), "interval", 30);
                j_set_bool(pl.obj(), "shuffle", false);
            }
            if (sub == "create" || !name.empty()) {
                if (sub == "set" && args.size() >= 3 && !starts_with(args[2], "--")) j_set_string(pl.obj(), "name", name);
            }
            if (have_interval) {
                if (interval == static_cast<double>(static_cast<int>(interval))) j_set_int(pl.obj(), "interval", static_cast<int>(interval));
                else j_set_double(pl.obj(), "interval", interval);
            }
            if (have_shuffle) j_set_bool(pl.obj(), "shuffle", shuffle);
            if (have_items) j_set_node(pl.obj(), "items", jn_str_array(items));
            std::string req = "{\"cmd\":\"playlist_upsert\",\"playlist\":" + pl.dump(false) + "}";
            return ipc_call(req);
        } catch (const std::exception& exc) {
            std::fprintf(stderr, "livewall: %s\n", exc.what());
            return 1;
        }
    }
    std::fprintf(stderr, "livewall: unknown playlist subcommand: %s\n", sub.c_str());
    return 2;
}

int cmd_setting(const std::vector<std::string>& args) {
    if (args.empty() || args[0] == "get") {
        return ipc_call("{\"cmd\":\"status\"}");
    }
    if (args[0] == "set") {
        if (args.size() < 3) {
            std::fprintf(stderr, "usage: livewall setting set <key> <value>\n");
            return 2;
        }
        std::string req = "{\"cmd\":\"update_settings\",\"settings\":{" + json_string_escape(args[1]) + ":" + value_to_json(args[2]) + "}}";
        return ipc_call(req);
    }
    std::fprintf(stderr, "livewall: unknown setting subcommand: %s\n", args[0].c_str());
    return 2;
}

int cmd_scene(const std::vector<std::string>& args) {
    if (args.empty() || args[0] != "save") {
        std::fprintf(stderr, "usage: livewall scene save --title T --scene FILE [--thumbnail FILE] [--asset rel=path]\n");
        return 2;
    }
    std::string title, scene_file, scene_json, thumbnail_file, author = "You", desc;
    std::vector<std::pair<std::string, std::string>> assets;
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--title" && i + 1 < args.size()) title = args[++i];
        else if (args[i] == "--scene" && i + 1 < args.size()) scene_file = args[++i];
        else if (args[i] == "--scene-json" && i + 1 < args.size()) scene_json = args[++i];
        else if (args[i] == "--thumbnail" && i + 1 < args.size()) thumbnail_file = args[++i];
        else if (args[i] == "--author" && i + 1 < args.size()) author = args[++i];
        else if (args[i] == "--description" && i + 1 < args.size()) desc = args[++i];
        else if (args[i] == "--asset" && i + 1 < args.size()) {
            auto eq = args[++i].find('=');
            if (eq != std::string::npos) assets.push_back({args[i].substr(0, eq), args[i].substr(eq + 1)});
        }
    }
    if (title.empty()) { std::fprintf(stderr, "livewall: --title is required\n"); return 2; }
    if (scene_json.empty()) {
        if (scene_file.empty() || !read_file(scene_file, scene_json, 8 * 1024 * 1024)) {
            std::fprintf(stderr, "livewall: cannot read scene file\n");
            return 2;
        }
    }
    std::string thumb_b64;
    if (!thumbnail_file.empty()) {
        std::string data;
        if (!read_file(thumbnail_file, data, 32 * 1024 * 1024)) { std::fprintf(stderr, "livewall: cannot read thumbnail\n"); return 2; }
        thumb_b64 = base64_encode(data);
    }
    std::string req = "{\"cmd\":\"save_scene\",\"title\":" + json_string_escape(title) +
                      ",\"author\":" + json_string_escape(author) + ",\"description\":" + json_string_escape(desc) +
                      ",\"scene_json\":" + json_string_escape(scene_json);
    if (!thumb_b64.empty()) req += ",\"thumbnail_b64\":" + json_string_escape(thumb_b64);
    if (!assets.empty()) {
        req += ",\"assets\":{";
        for (std::size_t i = 0; i < assets.size(); ++i) {
            if (i) req += ",";
            req += json_string_escape(assets[i].first) + ":" + json_string_escape(assets[i].second);
        }
        req += "}";
    }
    req += "}";
    return ipc_call(req);
}

int cmd_autostart(const std::vector<std::string>& args) {
    std::string action = args.empty() ? "status" : args[0];
    fs::path file = paths::autostart_file();
    if (action == "enable" || action == "disable") {
        bool enable = action == "enable";
        std::error_code ec;
        if (enable) {
            fs::create_directories(file.parent_path(), ec);
            std::string exe = self_exe();
            std::string content =
                "[Desktop Entry]\nType=Application\nName=LiveWall Engine\nComment=Live desktop wallpapers\nExec=\"" + exe +
                "\" _daemon\nIcon=livewall\nTerminal=false\nX-GNOME-Autostart-enabled=true\n";
            if (!write_file_atomic(file, content)) {
                std::fprintf(stderr, "livewall: cannot write %s\n", file.c_str());
                return 1;
            }
            ::chmod(file.c_str(), 0644);
        } else {
            fs::remove(file, ec);
        }
        if (ipc::ping(paths::socket_path(), nullptr, 300)) {
            ipc_call("{\"cmd\":\"update_settings\",\"settings\":{\"autostart\":" + std::string(enable ? "true" : "false") + "}}", nullptr, false);
        }
    } else if (action != "status") {
        std::fprintf(stderr, "usage: livewall autostart enable|disable|status\n");
        return 2;
    }
    bool enabled = fs::is_regular_file(file);
    std::printf("{\"ok\":true,\"enabled\":%s,\"file\":%s}\n", enabled ? "true" : "false", json_string_escape(file.string()).c_str());
    return 0;
}

// When hardware acceleration is disabled, keep GL/EGL on Mesa's software
// vendor instead of loading the GPU vendor's EGL/compiler stack into every
// LiveWall process (saves ~100 MB PSS on NVIDIA systems).
void configure_software_gl_from_settings() {
    if (std::getenv("__EGL_VENDOR_LIBRARY_FILENAMES")) return;
    bool hw = true;
    std::string text;
    if (read_file(paths::config_dir() / "settings.json", text, 1024 * 1024)) {
        try {
            JDoc d = JDoc::parse(text, "settings");
            hw = jbool(d.obj(), "hardware_acceleration", true);
        } catch (const std::exception&) {
        }
    }
    if (hw) return;
    static const char* kMesa = "/usr/share/glvnd/egl_vendor.d/50_mesa.json";
    if (fs::is_regular_file(kMesa)) g_setenv("__EGL_VENDOR_LIBRARY_FILENAMES", kMesa, FALSE);
    if (!g_getenv("LIBGL_ALWAYS_SOFTWARE")) g_setenv("LIBGL_ALWAYS_SOFTWARE", "1", FALSE);
    if (!g_getenv("WEBKIT_DISABLE_DMABUF_RENDERER")) g_setenv("WEBKIT_DISABLE_DMABUF_RENDERER", "1", FALSE);
    if (!g_getenv("WEBKIT_DISABLE_COMPOSITING_MODE")) g_setenv("WEBKIT_DISABLE_COMPOSITING_MODE", "1", FALSE);
}

} // namespace

int main(int argc, char** argv) {
    configure_software_gl_from_settings();
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    if (args.empty()) {
        if (ensure_engine() != 0) return 1;
        return ui::run_ui();
    }
    std::string cmd = args[0];
    std::vector<std::string> rest(args.begin() + 1, args.end());

    if (cmd == "help" || cmd == "--help" || cmd == "-h") { print_help(); return 0; }
    if (cmd == "version" || cmd == "--version" || cmd == "-V") { std::printf("livewall %s\n", LIVEWALL_VERSION); return 0; }
    if (cmd == "run" || cmd == "_daemon") {
        fs::path layout;
        for (std::size_t i = 0; i < rest.size(); ++i) {
            if (rest[i] == "--layout" && i + 1 < rest.size()) layout = rest[++i];
        }
        try {
            engine::Daemon daemon(layout);
            return daemon.run();
        } catch (const std::exception& exc) {
            std::fprintf(stderr, "livewall daemon: %s\n", exc.what());
            return 1;
        }
    }
    if (cmd == "ui") {
        if (ensure_engine() != 0) return 1;
        return ui::run_ui();
    }
    if (cmd == "list") return cmd_list(rest);
    if (cmd == "autostart") return cmd_autostart(rest);
    if (cmd == "ping") {
        if (!ipc::ping(paths::socket_path(), nullptr, 400)) {
            std::printf("{\"ok\":false,\"running\":false}\n");
            return 1;
        }
        return ipc_call("{\"cmd\":\"ping\"}");
    }
    if (cmd == "scene") {
        if (ensure_engine() != 0) return 1;
        return cmd_scene(rest);
    }
    if (cmd == "quit") {
        if (!ipc::ping(paths::socket_path(), nullptr, 400)) {
            std::printf("{\"ok\":true,\"running\":false}\n");
            return 0;
        }
        return ipc_call("{\"cmd\":\"quit\"}");
    }
    // Commands below need a running engine.
    if (ensure_engine() != 0) return 1;
    if (cmd == "status") return ipc_call("{\"cmd\":\"status\"}");
    if (cmd == "pause") return ipc_call("{\"cmd\":\"pause\"}");
    if (cmd == "resume") return ipc_call("{\"cmd\":\"resume\"}");
    if (cmd == "screensaver") {
        std::string action = rest.empty() ? "on" : rest[0];
        std::string extra = "\"action\":" + json_string_escape(action);
        return ipc_call(ipc::make_request("screensaver", extra));
    }
    if (cmd == "apply" || cmd == "next" || cmd == "prev") {
        std::string extra, target, monitor;
        for (std::size_t i = 0; i < rest.size(); ++i) {
            if (rest[i] == "--monitor" && i + 1 < rest.size()) monitor = rest[++i];
            else if (target.empty()) target = rest[i];
        }
        if (cmd == "apply") {
            if (target.empty()) { std::fprintf(stderr, "usage: livewall apply <wallpaper-id> [--monitor M]\n"); return 2; }
            extra = "\"wallpaper\":" + json_string_escape(target);
        } else if (!target.empty()) {
            monitor = target;
        }
        if (!monitor.empty()) extra += std::string(extra.empty() ? "" : ",") + "\"monitor\":" + json_string_escape(monitor);
        return ipc_call(ipc::make_request(cmd, extra));
    }
    if (cmd == "import") {
        std::string path, title, extra;
        for (std::size_t i = 0; i < rest.size(); ++i) {
            if (rest[i] == "--title" && i + 1 < rest.size()) title = rest[++i];
            else if (path.empty()) path = rest[i];
        }
        if (path.empty()) { std::fprintf(stderr, "usage: livewall import <path> [--title T]\n"); return 2; }
        extra = "\"path\":" + json_string_escape(fs::absolute(path).string());
        if (!title.empty()) extra += ",\"title\":" + json_string_escape(title);
        return ipc_call(ipc::make_request("import", extra));
    }
    if (cmd == "export") {
        if (rest.size() < 2) { std::fprintf(stderr, "usage: livewall export <id> <dest>\n"); return 2; }
        std::string extra = "\"id\":" + json_string_escape(rest[0]) + ",\"dest\":" + json_string_escape(fs::absolute(rest[1]).string());
        return ipc_call(ipc::make_request("export", extra));
    }
    if (cmd == "remove" || cmd == "delete") {
        if (rest.empty()) { std::fprintf(stderr, "usage: livewall remove <id>\n"); return 2; }
        return ipc_call(ipc::make_request("delete_wallpaper", "\"id\":" + json_string_escape(rest[0])));
    }
    if (cmd == "playlist") return cmd_playlist(rest);
    if (cmd == "setting") return cmd_setting(rest);
    if (cmd == "set-wallpaper-setting") {
        if (rest.size() < 3) { std::fprintf(stderr, "usage: livewall set-wallpaper-setting <id> <key> <value>\n"); return 2; }
        std::string extra = "\"wallpaper\":" + json_string_escape(rest[0]) + ",\"key\":" + json_string_escape(rest[1]) +
                            ",\"value\":" + value_to_json(rest[2]);
        return ipc_call(ipc::make_request("set_wallpaper_setting", extra));
    }
    std::fprintf(stderr, "livewall: unknown command '%s' (try 'livewall help')\n", cmd.c_str());
    return 2;
}
