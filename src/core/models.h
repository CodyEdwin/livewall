// Core data models and validation shared by engine, daemon, UI and CLI.
#pragma once

#include "json_util.h"

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace lw {

using SettingValue = std::variant<std::string, double, bool>;

struct SettingOption {
    std::string value;
    std::string label;
};

struct SettingDef {
    std::string key;
    std::string type; // color | range | bool | select | text
    std::string label;
    std::string default_str;
    double default_num = 0.0;
    bool default_bool = false;
    double min = 0.0;
    double max = 1.0;
    double step = 0.01;
    int max_length = 200;
    std::vector<SettingOption> options;

    JsonNode* default_node() const;
};

struct Project {
    std::string id;
    std::string title;
    std::string type; // video | image | web | scene
    std::string entry;
    std::string thumbnail; // relative or empty
    std::string author = "Unknown";
    std::string description;
    std::vector<std::string> tags;
    int version = 1;
    std::vector<SettingDef> settings;
    std::string resolution;
    std::string created_at;
};

struct Playlist {
    std::string id;
    std::string name;
    std::vector<std::string> items;
    double interval = 30.0;
    bool shuffle = false;
};

struct Assignment {
    std::optional<std::string> wallpaper;
    std::optional<std::string> playlist;
};

struct Settings {
    std::string pause_mode = "fullscreen";   // fullscreen | any | never
    std::string pause_action = "pause";      // pause | stop
    bool screensaver_enabled = false;
    int screensaver_timeout = 300;
    std::string screensaver_playlist = "screensaver";
    bool hardware_acceleration = true;
    bool mute_video = true;
    int fps_limit = 60;
    bool autostart = false;
    bool desktop_icons = true;
};

struct State {
    std::map<std::string, Assignment> assignments;
    std::vector<Playlist> playlists;
    std::map<std::string, std::map<std::string, SettingValue>> wallpaper_settings;
};

// Validation / normalization -------------------------------------------------
std::string safe_relpath(const std::string& value, const std::string& field);
bool valid_setting_key(const std::string& key);
std::vector<SettingDef> validate_settings_defs(JsonArray* arr);
SettingDef validate_setting_def(JsonObject* raw);
std::vector<Playlist> default_playlists();
Playlist validate_playlist(JsonObject* raw);
Project validate_project(JsonObject* raw, bool require_id = true);

Settings default_settings();
Settings normalize_settings(JsonObject* raw);
Settings settings_from_json(const JDoc& doc);
JDoc settings_to_json(const Settings& s);
void settings_to_object(const Settings& s, JsonObject* out);

Playlist playlist_from_json(JsonObject* raw);
JDoc playlist_to_json(const Playlist& p);
void playlist_to_object(const Playlist& p, JsonObject* out);
JDoc playlists_to_json(const std::vector<Playlist>& list);

State normalize_state(JsonObject* raw);
JDoc state_to_json(const State& state);

Assignment assignment_from_json(JsonNode* node);
JDoc assignment_to_json(const Assignment& a);

Project project_from_json(JsonObject* raw, bool require_id = true);
JDoc project_to_json(const Project& p);
void project_to_object(const Project& p, JsonObject* out);

SettingValue normalize_setting_value(const SettingDef& def, const SettingValue* value);
std::map<std::string, SettingValue> setting_defaults(const std::vector<SettingDef>& defs);
std::map<std::string, SettingValue> normalize_wallpaper_settings(const std::vector<SettingDef>& defs,
                                                                 const std::map<std::string, SettingValue>& values);
JsonNode* setting_value_to_node(const SettingValue& v);
std::optional<SettingValue> setting_value_from_node(JsonNode* n);
JDoc setting_values_to_json(const std::map<std::string, SettingValue>& values);
std::vector<std::string> valid_wallpaper_types();

} // namespace lw
