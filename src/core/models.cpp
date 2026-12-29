#include "models.h"

#include <cmath>
#include <cstdlib>
#include <regex>
#include <set>

namespace lw {

static bool is_number_node(JsonNode* n, double* out = nullptr) {
    if (!n || !JSON_NODE_HOLDS_VALUE(n)) return false;
    GType t = json_node_get_value_type(n);
    if (t == G_TYPE_INT64) {
        if (out) *out = static_cast<double>(json_node_get_int(n));
        return true;
    }
    if (t == G_TYPE_DOUBLE) {
        if (out) *out = json_node_get_double(n);
        return true;
    }
    return false;
}

std::string safe_relpath(const std::string& value, const std::string& field) {
    if (value.empty()) throw Error(field + " must be a non-empty relative path");
    if (value.find('\0') != std::string::npos || value.find('\\') != std::string::npos)
        throw Error(field + " contains forbidden characters");
    if (value[0] == '/') throw Error(field + " must be relative");
    std::vector<std::string> parts;
    std::string cur;
    for (char c : value) {
        if (c == '/') {
            parts.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    parts.push_back(cur);
    for (const auto& p : parts) {
        if (p.empty() || p == "." || p == "..") throw Error(field + " must stay inside the wallpaper package");
        if (p[0] == '.') throw Error(field + " must not contain hidden path segments");
    }
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out.push_back('/');
        out += parts[i];
    }
    return out;
}

bool valid_setting_key(const std::string& key) {
    static const std::regex re("^[A-Za-z_][A-Za-z0-9_-]{0,31}$");
    return std::regex_match(key, re);
}

static std::string require_string(JsonObject* o, const char* key, const std::string& field, bool allow_empty = false) {
    if (!jhas(o, key)) throw Error(field + " is required");
    JsonNode* n = json_object_get_member(o, key);
    if (!n || !JSON_NODE_HOLDS_VALUE(n) || json_node_get_value_type(n) != G_TYPE_STRING)
        throw Error(field + " must be a string");
    std::string v = trim(json_node_get_string(n));
    if (!allow_empty && v.empty()) throw Error(field + " must not be empty");
    return v;
}

static std::string opt_string(JsonObject* o, const char* key, const std::string& field, const std::string& def,
                              std::size_t max_len = 2000) {
    if (!jhas(o, key) || json_object_get_member(o, key) == nullptr || JSON_NODE_HOLDS_NULL(json_object_get_member(o, key)))
        return def;
    JsonNode* n = json_object_get_member(o, key);
    if (!JSON_NODE_HOLDS_VALUE(n) || json_node_get_value_type(n) != G_TYPE_STRING)
        throw Error(field + " must be a string");
    std::string v = json_node_get_string(n);
    if (v.size() > max_len) throw Error(field + " is too long (max " + std::to_string(max_len) + ")");
    return v;
}

static std::string valid_color(const std::string& v, const std::string& field) {
    static const std::regex hex("^#[0-9a-fA-F]{6}$");
    if (!std::regex_match(v, hex)) throw Error(field + " must be a #rrggbb color");
    return to_lower(v);
}

JsonNode* SettingDef::default_node() const {
    if (type == "color" || type == "text" || type == "select") return jn_string(default_str);
    if (type == "range") return jn_double(default_num);
    return jn_bool(default_bool);
}

SettingDef validate_setting_def(JsonObject* raw) {
    if (!raw) throw Error("setting definition must be an object");
    SettingDef d;
    d.key = jstr(raw, "key");
    if (!valid_setting_key(d.key)) throw Error("invalid setting key: " + d.key);
    d.type = jstr(raw, "type");
    static const std::set<std::string> kinds = {"color", "range", "bool", "select", "text"};
    if (!kinds.count(d.type)) throw Error("setting " + d.key + ": unsupported type " + d.type);
    d.label = trim(jstr(raw, "label", d.key));
    if (d.label.empty() || d.label.size() > 60) throw Error("setting " + d.key + ": invalid label");
    if (d.type == "color") {
        d.default_str = valid_color(jstr(raw, "default", "#7c5cff"), "setting " + d.key + " default");
    } else if (d.type == "range") {
        d.min = jdouble(raw, "min", 0.0);
        d.max = jdouble(raw, "max", 1.0);
        if (d.max <= d.min) throw Error("setting " + d.key + ": max must be greater than min");
        d.step = jdouble(raw, "step", (d.max - d.min) / 100.0);
        if (d.step <= 0) throw Error("setting " + d.key + ": step must be positive");
        d.default_num = std::min(d.max, std::max(d.min, jdouble(raw, "default", d.min)));
    } else if (d.type == "bool") {
        if (jhas(raw, "default")) {
            JsonNode* n = json_object_get_member(raw, "default");
            if (!JSON_NODE_HOLDS_VALUE(n) || json_node_get_value_type(n) != G_TYPE_BOOLEAN)
                throw Error("setting " + d.key + ": bool default must be true or false");
            d.default_bool = json_node_get_boolean(n);
        }
    } else if (d.type == "select") {
        JsonArray* arr = jarr(raw, "options");
        if (!arr) throw Error("setting " + d.key + ": select needs options");
        guint n = json_array_get_length(arr);
        if (n == 0 || n > 20) throw Error("setting " + d.key + ": select needs 1-20 options");
        std::set<std::string> seen;
        for (guint i = 0; i < n; ++i) {
            JsonNode* item = json_array_get_element(arr, i);
            SettingOption opt;
            if (item && JSON_NODE_HOLDS_OBJECT(item)) {
                JsonObject* io = json_node_get_object(item);
                opt.value = trim(jstr(io, "value"));
                opt.label = trim(jstr(io, "label", opt.value));
            } else if (item && JSON_NODE_HOLDS_VALUE(item) && json_node_get_value_type(item) == G_TYPE_STRING) {
                opt.value = opt.label = trim(json_node_get_string(item));
            }
            if (opt.value.empty() || opt.value.size() > 40 || seen.count(opt.value))
                throw Error("setting " + d.key + ": invalid or duplicate option '" + opt.value + "'");
            seen.insert(opt.value);
            if (opt.label.size() > 60) opt.label.resize(60);
            d.options.push_back(opt);
        }
        d.default_str = jstr(raw, "default", d.options.front().value);
        if (!seen.count(d.default_str)) throw Error("setting " + d.key + ": default not in options");
    } else { // text
        d.default_str = opt_string(raw, "default", "setting " + d.key + " default", "", 200);
        if (jhas(raw, "max_length")) {
            double ml = 0;
            if (!is_number_node(json_object_get_member(raw, "max_length"), &ml))
                throw Error("setting " + d.key + ": max_length must be a number");
            d.max_length = std::max(1, std::min(200, static_cast<int>(ml)));
        }
    }
    return d;
}

std::vector<SettingDef> validate_settings_defs(JsonArray* arr) {
    std::vector<SettingDef> out;
    if (!arr) return out;
    guint n = json_array_get_length(arr);
    if (n > 24) throw Error("too many settings (max 24)");
    std::set<std::string> keys;
    for (guint i = 0; i < n; ++i) {
        JsonNode* item = json_array_get_element(arr, i);
        if (!item || !JSON_NODE_HOLDS_OBJECT(item)) throw Error("setting definition must be an object");
        SettingDef d = validate_setting_def(json_node_get_object(item));
        if (keys.count(d.key)) throw Error("duplicate setting key: " + d.key);
        keys.insert(d.key);
        out.push_back(std::move(d));
    }
    return out;
}

JsonNode* setting_value_to_node(const SettingValue& v) {
    if (std::holds_alternative<std::string>(v)) return jn_string(std::get<std::string>(v));
    if (std::holds_alternative<double>(v)) return jn_double(std::get<double>(v));
    return jn_bool(std::get<bool>(v));
}

std::optional<SettingValue> setting_value_from_node(JsonNode* n) {
    if (!n || !JSON_NODE_HOLDS_VALUE(n)) return std::nullopt;
    GType t = json_node_get_value_type(n);
    if (t == G_TYPE_STRING) return SettingValue(std::string(json_node_get_string(n)));
    if (t == G_TYPE_BOOLEAN) return SettingValue(static_cast<bool>(json_node_get_boolean(n)));
    if (t == G_TYPE_INT64 || t == G_TYPE_DOUBLE) {
        double d = (t == G_TYPE_INT64) ? static_cast<double>(json_node_get_int(n)) : json_node_get_double(n);
        if (!std::isfinite(d)) return std::nullopt;
        return SettingValue(d);
    }
    return std::nullopt;
}

static bool parse_double_value(const SettingValue& v, double& out) {
    if (std::holds_alternative<double>(v)) {
        out = std::get<double>(v);
        return std::isfinite(out);
    }
    if (std::holds_alternative<std::string>(v)) {
        try {
            std::size_t pos = 0;
            double d = std::stod(std::get<std::string>(v), &pos);
            if (pos == std::get<std::string>(v).size() && std::isfinite(d)) {
                out = d;
                return true;
            }
        } catch (...) {
        }
    }
    if (std::holds_alternative<bool>(v)) {
        out = std::get<bool>(v) ? 1.0 : 0.0;
        return true;
    }
    return false;
}

SettingValue normalize_setting_value(const SettingDef& def, const SettingValue* value) {
    if (def.type == "color") {
        if (value && std::holds_alternative<std::string>(*value)) {
            static const std::regex hex("^#[0-9a-fA-F]{6}$");
            const auto& s = std::get<std::string>(*value);
            if (std::regex_match(s, hex)) return to_lower(s);
        }
        return def.default_str;
    }
    if (def.type == "range") {
        double d = def.default_num;
        if (value && parse_double_value(*value, d)) d = std::min(def.max, std::max(def.min, d));
        return d;
    }
    if (def.type == "bool") {
        if (value) {
            if (std::holds_alternative<bool>(*value)) return std::get<bool>(*value);
            if (std::holds_alternative<double>(*value)) return std::get<double>(*value) != 0.0;
            if (std::holds_alternative<std::string>(*value)) {
                std::string s = to_lower(trim(std::get<std::string>(*value)));
                if (s == "1" || s == "true" || s == "yes" || s == "on") return true;
                if (s == "0" || s == "false" || s == "no" || s == "off") return false;
            }
        }
        return def.default_bool;
    }
    if (def.type == "select") {
        if (value && std::holds_alternative<std::string>(*value)) {
            for (const auto& opt : def.options) {
                if (opt.value == std::get<std::string>(*value)) return opt.value;
            }
        }
        return def.default_str;
    }
    // text
    if (value) {
        std::string s;
        if (std::holds_alternative<std::string>(*value)) s = std::get<std::string>(*value);
        else if (std::holds_alternative<double>(*value)) s = std::to_string(std::get<double>(*value));
        else s = std::get<bool>(*value) ? "true" : "false";
        if (static_cast<int>(s.size()) > def.max_length) s.resize(static_cast<std::size_t>(def.max_length));
        return s;
    }
    return def.default_str;
}

std::map<std::string, SettingValue> setting_defaults(const std::vector<SettingDef>& defs) {
    std::map<std::string, SettingValue> out;
    for (const auto& d : defs) out[d.key] = normalize_setting_value(d, nullptr);
    return out;
}

std::map<std::string, SettingValue> normalize_wallpaper_settings(const std::vector<SettingDef>& defs,
                                                                  const std::map<std::string, SettingValue>& values) {
    std::map<std::string, SettingValue> out;
    for (const auto& d : defs) {
        auto it = values.find(d.key);
        out[d.key] = normalize_setting_value(d, it == values.end() ? nullptr : &it->second);
    }
    return out;
}

JDoc setting_values_to_json(const std::map<std::string, SettingValue>& values) {
    JDoc doc = JDoc::object();
    for (const auto& [k, v] : values) j_set_node(doc.obj(), k.c_str(), setting_value_to_node(v));
    return doc;
}

// ------------------------------------------------------------------ project
Project validate_project(JsonObject* raw, bool require_id) {
    if (!raw) throw Error("project must be a JSON object");
    Project p;
    if (require_id || jhas(raw, "id")) {
        p.id = require_string(raw, "id", "project id");
        if (!valid_id(p.id)) throw Error("invalid project id");
    }
    p.title = require_string(raw, "title", "title");
    if (p.title.size() > 120) throw Error("title is too long (max 120)");
    p.type = require_string(raw, "type", "type");
    static const std::set<std::string> types = {"video", "image", "web", "scene"};
    if (!types.count(p.type)) throw Error("unsupported wallpaper type: " + p.type);
    p.entry = safe_relpath(require_string(raw, "entry", "entry"), "entry");
    if (jhas(raw, "thumbnail") && !JSON_NODE_HOLDS_NULL(json_object_get_member(raw, "thumbnail"))) {
        p.thumbnail = safe_relpath(jstr(raw, "thumbnail"), "thumbnail");
    }
    p.author = trim(jstr(raw, "author", "Unknown"));
    if (p.author.empty()) p.author = "Unknown";
    if (p.author.size() > 80) p.author.resize(80);
    p.description = opt_string(raw, "description", "description", "", 2000);
    p.description = trim(p.description);
    if (p.description.size() > 2000) throw Error("description is too long (max 2000)");
    JsonArray* tags = jarr(raw, "tags");
    if (jhas(raw, "tags") && !tags) throw Error("tags must be a list");
    if (tags) {
        guint n = json_array_get_length(tags);
        for (guint i = 0; i < n && p.tags.size() < 12; ++i) {
            JsonNode* item = json_array_get_element(tags, i);
            if (item && JSON_NODE_HOLDS_VALUE(item) && json_node_get_value_type(item) == G_TYPE_STRING) {
                std::string t = trim(json_node_get_string(item));
                if (!t.empty()) {
                    if (t.size() > 24) t.resize(24);
                    if (std::find(p.tags.begin(), p.tags.end(), t) == p.tags.end()) p.tags.push_back(t);
                }
            }
        }
    }
    if (jhas(raw, "version")) {
        JsonNode* vn = json_object_get_member(raw, "version");
        if (!vn || !JSON_NODE_HOLDS_VALUE(vn) || json_node_get_value_type(vn) != G_TYPE_INT64 || json_node_get_int(vn) < 1)
            throw Error("version must be a positive integer");
        p.version = static_cast<int>(json_node_get_int(vn));
    }
    if (jhas(raw, "settings")) {
        JsonNode* sn = json_object_get_member(raw, "settings");
        if (!sn || JSON_NODE_HOLDS_NULL(sn)) {
            // empty
        } else if (!JSON_NODE_HOLDS_ARRAY(sn)) {
            throw Error("settings must be a list");
        } else {
            p.settings = validate_settings_defs(json_node_get_array(sn));
        }
    }
    if (jhas(raw, "resolution") && !JSON_NODE_HOLDS_NULL(json_object_get_member(raw, "resolution"))) {
        std::string res = jstr(raw, "resolution");
        static const std::regex re("^[0-9]{2,5}x[0-9]{2,5}$");
        if (!std::regex_match(res, re)) throw Error("resolution must look like 1920x1080");
        p.resolution = res;
    }
    if (jhas(raw, "created_at") && !JSON_NODE_HOLDS_NULL(json_object_get_member(raw, "created_at"))) {
        p.created_at = jstr(raw, "created_at");
        if (p.created_at.size() > 40) throw Error("created_at is too long");
    }
    return p;
}

Project project_from_json(JsonObject* raw, bool require_id) { return validate_project(raw, require_id); }

void project_to_object(const Project& p, JsonObject* out) {
    if (!p.id.empty()) j_set_string(out, "id", p.id);
    j_set_string(out, "title", p.title);
    j_set_string(out, "type", p.type);
    j_set_string(out, "entry", p.entry);
    if (!p.thumbnail.empty()) j_set_string(out, "thumbnail", p.thumbnail);
    j_set_string(out, "author", p.author);
    j_set_string(out, "description", p.description);
    j_set_node(out, "tags", jn_str_array(p.tags));
    j_set_int(out, "version", p.version);
    JsonNode* sarr = jn_array();
    JsonArray* sa = json_node_get_array(sarr);
    for (const auto& d : p.settings) {
        JsonNode* dn = jn_object();
        JsonObject* dobj = json_node_get_object(dn);
        j_set_string(dobj, "key", d.key);
        j_set_string(dobj, "type", d.type);
        j_set_string(dobj, "label", d.label);
        if (d.type == "color" || d.type == "text" || d.type == "select") j_set_string(dobj, "default", d.default_str);
        else if (d.type == "range") {
            j_set_double(dobj, "min", d.min);
            j_set_double(dobj, "max", d.max);
            j_set_double(dobj, "step", d.step);
            j_set_double(dobj, "default", d.default_num);
        } else if (d.type == "bool") {
            j_set_bool(dobj, "default", d.default_bool);
        }
        if (d.type == "select") {
            JsonNode* oarr = jn_array();
            JsonArray* oa = json_node_get_array(oarr);
            for (const auto& opt : d.options) {
                JsonNode* on = jn_object();
                JsonObject* oo = json_node_get_object(on);
                j_set_string(oo, "value", opt.value);
                j_set_string(oo, "label", opt.label);
                j_arr_add_node(oa, on);
            }
            j_set_node(dobj, "options", oarr);
        }
        if (d.type == "text" && d.max_length != 200) j_set_int(dobj, "max_length", d.max_length);
        j_arr_add_node(sa, dn);
    }
    j_set_node(out, "settings", sarr);
    if (!p.resolution.empty()) j_set_string(out, "resolution", p.resolution);
    if (!p.created_at.empty()) j_set_string(out, "created_at", p.created_at);
}

JDoc project_to_json(const Project& p) {
    JDoc doc = JDoc::object();
    project_to_object(p, doc.obj());
    return doc;
}

// ------------------------------------------------------------------ playlists
std::vector<Playlist> default_playlists() {
    Playlist def{"default", "Default Mix", {"aurora-drift", "matrix-rain", "nebula-shader", "chromatic-tide"}, 30.0, false};
    Playlist saver{"screensaver", "Screensaver", {"aurora-drift", "starlight-clock", "nebula-shader"}, 30.0, true};
    return {def, saver};
}

Playlist validate_playlist(JsonObject* raw) {
    if (!raw) throw Error("playlist must be an object");
    Playlist p;
    p.id = jstr(raw, "id");
    if (!valid_id(p.id)) throw Error("invalid playlist id");
    p.name = trim(jstr(raw, "name"));
    if (p.name.empty() || p.name.size() > 60) throw Error("playlist " + p.id + ": invalid name");
    JsonArray* items = jarr(raw, "items");
    if (jhas(raw, "items") && !items) throw Error("playlist " + p.id + ": items must be a list");
    if (items) {
        guint n = json_array_get_length(items);
        for (guint i = 0; i < n && p.items.size() < 5000; ++i) {
            JsonNode* it = json_array_get_element(items, i);
            if (it && JSON_NODE_HOLDS_VALUE(it) && json_node_get_value_type(it) == G_TYPE_STRING) {
                std::string s = json_node_get_string(it);
                if (valid_id(s) && std::find(p.items.begin(), p.items.end(), s) == p.items.end()) p.items.push_back(s);
            }
        }
    }
    p.interval = jdouble(raw, "interval", 30.0);
    if (p.interval < 1.0 || p.interval > 86400.0) throw Error("playlist " + p.id + ": interval must be between 1 and 86400 seconds");
    if (jhas(raw, "shuffle")) {
        JsonNode* sn = json_object_get_member(raw, "shuffle");
        if (!sn || !JSON_NODE_HOLDS_VALUE(sn) || json_node_get_value_type(sn) != G_TYPE_BOOLEAN)
            throw Error("playlist " + p.id + ": shuffle must be true or false");
        p.shuffle = json_node_get_boolean(sn);
    }
    return p;
}

Playlist playlist_from_json(JsonObject* raw) { return validate_playlist(raw); }

void playlist_to_object(const Playlist& p, JsonObject* out) {
    j_set_string(out, "id", p.id);
    j_set_string(out, "name", p.name);
    j_set_node(out, "items", jn_str_array(p.items));
    if (p.interval == static_cast<double>(static_cast<int64_t>(p.interval))) j_set_int(out, "interval", static_cast<int64_t>(p.interval));
    else j_set_double(out, "interval", p.interval);
    j_set_bool(out, "shuffle", p.shuffle);
}

JDoc playlist_to_json(const Playlist& p) {
    JDoc d = JDoc::object();
    playlist_to_object(p, d.obj());
    return d;
}

JDoc playlists_to_json(const std::vector<Playlist>& list) {
    JDoc d = JDoc::array();
    JsonArray* a = d.arr();
    for (const auto& p : list) {
        JsonNode* n = jn_object();
        playlist_to_object(p, json_node_get_object(n));
        j_arr_add_node(a, n);
    }
    return d;
}

// ------------------------------------------------------------------ settings
Settings default_settings() { return Settings{}; }

Settings normalize_settings(JsonObject* raw) {
    Settings s;
    if (!raw) return s;
    std::string pm = jstr(raw, "pause_mode");
    if (pm == "fullscreen" || pm == "any" || pm == "never") s.pause_mode = pm;
    std::string pa = jstr(raw, "pause_action");
    if (pa == "pause" || pa == "stop") s.pause_action = pa;
    for (const char* k : {"screensaver_enabled", "hardware_acceleration", "mute_video", "autostart", "desktop_icons"}) {
        if (!jhas(raw, k)) continue;
        JsonNode* n = json_object_get_member(raw, k);
        if (n && JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_BOOLEAN) {
            bool b = json_node_get_boolean(n);
            if (std::string(k) == "screensaver_enabled") s.screensaver_enabled = b;
            else if (std::string(k) == "hardware_acceleration") s.hardware_acceleration = b;
            else if (std::string(k) == "mute_video") s.mute_video = b;
            else if (std::string(k) == "autostart") s.autostart = b;
            else s.desktop_icons = b;
        }
    }
    double timeout = 0;
    if (is_number_node(json_object_get_member(raw, "screensaver_timeout"), &timeout) && timeout >= 5 && timeout <= 86400)
        s.screensaver_timeout = static_cast<int>(timeout);
    std::string sp = jstr(raw, "screensaver_playlist", "\x01");
    if (sp == "" || valid_id(sp)) s.screensaver_playlist = sp;
    double fps = 0;
    if (is_number_node(json_object_get_member(raw, "fps_limit"), &fps) && (fps == 15 || fps == 30 || fps == 60))
        s.fps_limit = static_cast<int>(fps);
    return s;
}

void settings_to_object(const Settings& s, JsonObject* out) {
    j_set_string(out, "pause_mode", s.pause_mode);
    j_set_string(out, "pause_action", s.pause_action);
    j_set_bool(out, "screensaver_enabled", s.screensaver_enabled);
    j_set_int(out, "screensaver_timeout", s.screensaver_timeout);
    j_set_string(out, "screensaver_playlist", s.screensaver_playlist);
    j_set_bool(out, "hardware_acceleration", s.hardware_acceleration);
    j_set_bool(out, "mute_video", s.mute_video);
    j_set_int(out, "fps_limit", s.fps_limit);
    j_set_bool(out, "autostart", s.autostart);
    j_set_bool(out, "desktop_icons", s.desktop_icons);
}

JDoc settings_to_json(const Settings& s) {
    JDoc d = JDoc::object();
    settings_to_object(s, d.obj());
    return d;
}

Settings settings_from_json(const JDoc& doc) { return normalize_settings(doc.obj()); }

// ------------------------------------------------------------------ state
Assignment assignment_from_json(JsonNode* node) {
    Assignment a;
    if (!node) return a;
    if (JSON_NODE_HOLDS_VALUE(node) && json_node_get_value_type(node) == G_TYPE_STRING) {
        std::string s = json_node_get_string(node);
        if (valid_id(s)) a.wallpaper = s;
        return a;
    }
    if (!JSON_NODE_HOLDS_OBJECT(node)) return a;
    JsonObject* o = json_node_get_object(node);
    std::string wp = jstr(o, "wallpaper");
    if (valid_id(wp)) a.wallpaper = wp;
    std::string pl = jstr(o, "playlist");
    if (valid_id(pl)) a.playlist = pl;
    return a;
}

JDoc assignment_to_json(const Assignment& a) {
    JDoc d = JDoc::object();
    if (a.wallpaper) j_set_string(d.obj(), "wallpaper", *a.wallpaper); else j_set_null(d.obj(), "wallpaper");
    if (a.playlist) j_set_string(d.obj(), "playlist", *a.playlist); else j_set_null(d.obj(), "playlist");
    return d;
}

State normalize_state(JsonObject* raw) {
    State st;
    if (!raw) {
        st.playlists = default_playlists();
        return st;
    }
    if (jhas(raw, "playlists")) {
        JsonArray* arr = jarr(raw, "playlists");
        if (arr) {
            std::set<std::string> seen;
            guint n = json_array_get_length(arr);
            for (guint i = 0; i < n; ++i) {
                JsonNode* item = json_array_get_element(arr, i);
                if (!item || !JSON_NODE_HOLDS_OBJECT(item)) continue;
                try {
                    Playlist p = validate_playlist(json_node_get_object(item));
                    if (!seen.count(p.id)) {
                        seen.insert(p.id);
                        st.playlists.push_back(std::move(p));
                    }
                } catch (const Error&) {
                }
            }
        }
    } else {
        st.playlists = default_playlists();
    }
    JsonObject* assigns = jobj(raw, "assignments");
    if (assigns) {
        GList* members = json_object_get_members(assigns);
        for (GList* l = members; l; l = l->next) {
            const char* mon = static_cast<const char*>(l->data);
            if (!mon || !*mon || std::string(mon).size() > 80) continue;
            Assignment a = assignment_from_json(json_object_get_member(assigns, mon));
            if (a.wallpaper || a.playlist) st.assignments[mon] = a;
        }
        g_list_free(members);
    }
    JsonObject* ws = jobj(raw, "wallpaper_settings");
    if (ws) {
        GList* members = json_object_get_members(ws);
        for (GList* l = members; l; l = l->next) {
            const char* wid = static_cast<const char*>(l->data);
            if (!wid || !valid_id(wid)) continue;
            JsonNode* vn = json_object_get_member(ws, wid);
            if (!vn || !JSON_NODE_HOLDS_OBJECT(vn)) continue;
            JsonObject* vo = json_node_get_object(vn);
            std::map<std::string, SettingValue> clean;
            GList* vm = json_object_get_members(vo);
            for (GList* k = vm; k; k = k->next) {
                const char* key = static_cast<const char*>(k->data);
                if (!key || !valid_setting_key(key)) continue;
                auto v = setting_value_from_node(json_object_get_member(vo, key));
                if (v) clean[key] = *v;
            }
            g_list_free(vm);
            if (!clean.empty()) st.wallpaper_settings[wid] = clean;
        }
        g_list_free(members);
    }
    return st;
}

JDoc state_to_json(const State& st) {
    JDoc d = JDoc::object();
    j_set_int(d.obj(), "version", 1);
    JsonNode* an = jn_object();
    JsonObject* ao = json_node_get_object(an);
    for (const auto& [mid, a] : st.assignments) {
        JsonNode* n = jn_object();
        JsonObject* o = json_node_get_object(n);
        if (a.wallpaper) j_set_string(o, "wallpaper", *a.wallpaper); else j_set_null(o, "wallpaper");
        if (a.playlist) j_set_string(o, "playlist", *a.playlist); else j_set_null(o, "playlist");
        j_set_node(ao, mid.c_str(), n);
    }
    j_set_node(d.obj(), "assignments", an);
    j_set_node(d.obj(), "playlists", playlists_to_json(st.playlists).release());
    JsonNode* wn = jn_object();
    JsonObject* wo = json_node_get_object(wn);
    for (const auto& [wid, vals] : st.wallpaper_settings) {
        JsonNode* vn = jn_object();
        JsonObject* vo = json_node_get_object(vn);
        for (const auto& [k, v] : vals) j_set_node(vo, k.c_str(), setting_value_to_node(v));
        j_set_node(wo, wid.c_str(), vn);
    }
    j_set_node(d.obj(), "wallpaper_settings", wn);
    return d;
}

std::vector<std::string> valid_wallpaper_types() { return {"video", "image", "web", "scene"}; }

} // namespace lw
