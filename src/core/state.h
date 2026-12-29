// Persistent settings and engine state with atomic JSON writes.
#pragma once

#include "models.h"

namespace lw {

class Store {
public:
    explicit Store(const fs::path& config_dir = {});

    fs::path config_dir;
    fs::path settings_path;
    fs::path state_path;
    Settings settings;
    State state;

    void load();
    void save_settings() const;
    void save_state() const;

    Settings update_settings(JsonObject* changes);
    void set_settings(const Settings& s);

    std::vector<Playlist>& playlists();
    const std::vector<Playlist>& playlists() const;
    Playlist* get_playlist(const std::string& id);
    const Playlist* get_playlist(const std::string& id) const;
    Playlist upsert_playlist(JsonObject* raw);
    bool delete_playlist(const std::string& id);

    Assignment get_assignment(const std::string& monitor_id) const;
    Assignment set_assignment(const std::string& monitor_id, const std::optional<std::string>& wallpaper,
                              const std::optional<std::string>& playlist);

    const std::map<std::string, SettingValue>& stored_wallpaper_settings(const std::string& wallpaper_id) const;
    void set_wallpaper_setting(const std::string& wallpaper_id, const std::string& key, const SettingValue& value);
    void reset_wallpaper_settings(const std::string& wallpaper_id);
};

} // namespace lw
