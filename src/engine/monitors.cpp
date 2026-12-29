#include "monitors.h"

#include "core/util.h"

#include <gdk/gdk.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace lw::engine {

namespace {
constexpr int kMaxMonitors = 16;

int to_int(JsonObject* o, const char* key, int def, int lo, int hi) {
    if (!jhas(o, key)) return def;
    double v = jdouble(o, key, std::nan(""));
    if (!std::isfinite(v)) throw Error(std::string("monitor ") + key + " must be a number");
    long iv = std::lround(v);
    if (iv < lo || iv > hi) throw Error(std::string("monitor ") + key + " out of range");
    return static_cast<int>(iv);
}
} // namespace

std::string sanitize_monitor_id(const std::string& name, const std::string& fallback) {
    std::string out;
    for (unsigned char c : trim(name)) {
        if (std::isalnum(c) || c == '.' || c == '_' || c == '-') out.push_back(static_cast<char>(c));
        else if (!out.empty() && out.back() != '-') out.push_back('-');
    }
    while (!out.empty() && (out.front() == '-' || out.front() == '.' || out.front() == '_')) out.erase(out.begin());
    while (!out.empty() && (out.back() == '-' || out.back() == '.' || out.back() == '_')) out.pop_back();
    if (out.size() > 60) out.resize(60);
    return out.empty() ? fallback : out;
}

JsonNode* Monitor::to_json_node() const {
    JsonNode* n = jn_object();
    JsonObject* o = json_node_get_object(n);
    j_set_string(o, "id", id);
    j_set_string(o, "name", name);
    j_set_int(o, "x", x);
    j_set_int(o, "y", y);
    j_set_int(o, "width", width);
    j_set_int(o, "height", height);
    j_set_bool(o, "primary", primary);
    return n;
}

std::vector<Monitor> validate_layout(JsonNode* root) {
    if (!root) throw Error("monitor layout must be a non-empty list");
    JsonArray* arr = nullptr;
    if (JSON_NODE_HOLDS_ARRAY(root)) {
        arr = json_node_get_array(root);
    } else if (JSON_NODE_HOLDS_OBJECT(root)) {
        JsonNode* m = json_object_get_member(json_node_get_object(root), "monitors");
        if (m && JSON_NODE_HOLDS_ARRAY(m)) arr = json_node_get_array(m);
    }
    if (!arr) throw Error("monitor layout must be a non-empty list");
    guint n = json_array_get_length(arr);
    if (n == 0) throw Error("monitor layout must be a non-empty list");
    if (n > kMaxMonitors) throw Error("too many monitors (max 16)");
    std::vector<Monitor> out;
    std::set<std::string> seen;
    for (guint i = 0; i < n; ++i) {
        JsonNode* item = json_array_get_element(arr, i);
        if (!item || !JSON_NODE_HOLDS_OBJECT(item)) throw Error("monitor #" + std::to_string(i) + " must be an object");
        JsonObject* o = json_node_get_object(item);
        std::string raw_id = jstr(o, "id");
        if (raw_id.empty()) raw_id = jstr(o, "name");
        if (raw_id.empty()) raw_id = "MONITOR-" + std::to_string(i + 1);
        Monitor m;
        m.id = sanitize_monitor_id(raw_id, "MONITOR-" + std::to_string(i + 1));
        if (seen.count(m.id)) throw Error("duplicate monitor id: " + m.id);
        seen.insert(m.id);
        m.name = jstr(o, "name", m.id);
        m.width = to_int(o, "width", 1920, 100, 20000);
        m.height = to_int(o, "height", 1080, 100, 20000);
        m.x = to_int(o, "x", 0, -30000, 30000);
        m.y = to_int(o, "y", 0, -30000, 30000);
        m.primary = jbool(o, "primary", i == 0);
        out.push_back(m);
    }
    // Keep at most one primary, and ensure one exists.
    int first_primary = -1;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i].primary) {
            if (first_primary < 0) first_primary = static_cast<int>(i);
            else out[i].primary = false;
        }
    }
    if (first_primary < 0) out[0].primary = true;
    else
        for (std::size_t i = 0; i < out.size(); ++i) out[i].primary = (static_cast<int>(i) == first_primary);
    return out;
}

std::vector<Monitor> load_layout_file(const fs::path& path) {
    try {
        JDoc doc = JDoc::parse_file(path, "monitor layout");
        return validate_layout(doc.root());
    } catch (const Error&) {
        throw;
    } catch (const std::exception& exc) {
        throw Error(std::string("cannot read monitor layout: ") + exc.what());
    }
}

std::vector<Monitor> discover_monitors() {
    try {
        GdkDisplay* display = gdk_display_get_default();
        if (!display) throw Error("no display");
        int n = gdk_display_get_n_monitors(display);
        std::vector<Monitor> out;
        std::set<std::string> used;
        for (int i = 0; i < n; ++i) {
            GdkMonitor* mon = gdk_display_get_monitor(display, i);
            if (!mon) continue;
            GdkRectangle geom{};
            gdk_monitor_get_geometry(mon, &geom);
            const char* model = gdk_monitor_get_model(mon);
            std::string base = sanitize_monitor_id(model ? model : "", "MONITOR-" + std::to_string(i + 1));
            std::string mid = base;
            int suffix = 2;
            while (used.count(mid)) mid = base + "-" + std::to_string(suffix++);
            used.insert(mid);
            Monitor m;
            m.id = mid;
            m.name = (model && *model) ? model : mid;
            m.x = geom.x;
            m.y = geom.y;
            m.width = std::max(1, geom.width);
            m.height = std::max(1, geom.height);
            m.primary = gdk_monitor_is_primary(mon);
            out.push_back(m);
        }
        if (out.empty()) throw Error("no monitors");
        bool any_primary = false;
        for (const auto& m : out) any_primary = any_primary || m.primary;
        if (!any_primary) out[0].primary = true;
        std::sort(out.begin(), out.end(), [](const Monitor& a, const Monitor& b) {
            if (a.x != b.x) return a.x < b.x;
            if (a.y != b.y) return a.y < b.y;
            return a.id < b.id;
        });
        return out;
    } catch (const std::exception&) {
        Monitor m;
        m.id = "MONITOR-1";
        m.name = "MONITOR-1";
        m.primary = true;
        return {m};
    }
}

} // namespace lw::engine
