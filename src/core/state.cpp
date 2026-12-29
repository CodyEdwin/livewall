#include "state.h"

#include "paths.h"

#include <algorithm>
#include <chrono>

namespace lw {

static JDoc read_object_or_backup(const fs::path& path) {
    std::error_code ec;
    if (!fs::exists(path, ec)) return JDoc::object();
    try {
        JDoc doc = JDoc::parse_file(path, "JSON");
        if (!doc.is_object()) throw Error("root is not an object");
        return doc;
    } catch (const Error&) {
        try {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch()).count();
            fs::rename(path, path.string() + ".corrupt-" + std::to_string(ms), ec);
        } catch (...) {
        }
        return JDoc::object();
    }
}

Store::Store(const fs::path& cfg) : config_dir(cfg.empty() ? paths::config_dir() : cfg) {
    settings_path = config_dir / "settings.json";
    state_path = config_dir / "state.json";
    settings = default_settings();
    state = normalize_state(nullptr);
    load();
}

void Store::load() {
    JDoc sdoc = read_object_or_backup(settings_path);
    settings = normalize_settings(sdoc.obj());
    std::error_code ec;
    bool state_existed = fs::exists(state_path, ec);
    JDoc stdoc = read_object_or_backup(state_path);
    if (!state_existed) {
        state = normalize_state(nullptr);
        save_state();
    } else {
        state = normalize_state(stdoc.obj());
    }
}

void Store::save_settings() const { settings_to_json(settings).write_file(settings_path, true); }
void Store::save_state() const { state_to_json(state).write_file(state_path, true); }

Settings Store::update_settings(JsonObject* changes) {
    JDoc merged = settings_to_json(settings);
    if (changes) {
        GList* members = json_object_get_members(changes);
        for (GList* l = members; l; l = l->next) {
            const char* k = static_cast<const char*>(l->data);
            JsonNode* v = json_object_get_member(changes, k);
            json_object_set_member(merged.obj(), k, json_node_copy(v));
        }
        g_list_free(members);
    }
    settings = normalize_settings(merged.obj());
    save_settings();
    return settings;
}

void Store::set_settings(const Settings& s) {
    settings = s;
    save_settings();
}

std::vector<Playlist>& Store::playlists() { return state.playlists; }
const std::vector<Playlist>& Store::playlists() const { return state.playlists; }

Playlist* Store::get_playlist(const std::string& id) {
    for (auto& p : state.playlists)
        if (p.id == id) return &p;
    return nullptr;
}
const Playlist* Store::get_playlist(const std::string& id) const {
    for (const auto& p : state.playlists)
        if (p.id == id) return &p;
    return nullptr;
}

Playlist Store::upsert_playlist(JsonObject* raw) {
    Playlist p = validate_playlist(raw);
    bool found = false;
    for (auto& existing : state.playlists) {
        if (existing.id == p.id) {
            existing = p;
            found = true;
            break;
        }
    }
    if (!found) state.playlists.push_back(p);
    save_state();
    return p;
}

bool Store::delete_playlist(const std::string& id) {
    auto& pls = state.playlists;
    auto it = std::find_if(pls.begin(), pls.end(), [&](const Playlist& p) { return p.id == id; });
    if (it == pls.end()) return false;
    pls.erase(it);
    for (auto& [mid, a] : state.assignments) {
        if (a.playlist && *a.playlist == id) a.playlist.reset();
    }
    if (settings.screensaver_playlist == id) {
        settings.screensaver_playlist.clear();
        save_settings();
    }
    save_state();
    return true;
}

Assignment Store::get_assignment(const std::string& monitor_id) const {
    auto it = state.assignments.find(monitor_id);
    return it == state.assignments.end() ? Assignment{} : it->second;
}

Assignment Store::set_assignment(const std::string& monitor_id, const std::optional<std::string>& wallpaper,
                                 const std::optional<std::string>& playlist) {
    Assignment a{wallpaper, playlist};
    state.assignments[monitor_id] = a;
    save_state();
    return a;
}

const std::map<std::string, SettingValue>& Store::stored_wallpaper_settings(const std::string& wallpaper_id) const {
    static const std::map<std::string, SettingValue> empty;
    auto it = state.wallpaper_settings.find(wallpaper_id);
    return it == state.wallpaper_settings.end() ? empty : it->second;
}

void Store::set_wallpaper_setting(const std::string& wallpaper_id, const std::string& key, const SettingValue& value) {
    state.wallpaper_settings[wallpaper_id][key] = value;
    save_state();
}

void Store::reset_wallpaper_settings(const std::string& wallpaper_id) {
    if (state.wallpaper_settings.erase(wallpaper_id)) save_state();
}

} // namespace lw
