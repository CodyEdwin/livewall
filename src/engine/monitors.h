// Monitor discovery and layout overrides.
#pragma once

#include "core/json_util.h"

#include <optional>
#include <string>
#include <vector>

namespace lw::engine {

struct Monitor {
    std::string id;
    std::string name;
    int x = 0;
    int y = 0;
    int width = 1920;
    int height = 1080;
    bool primary = false;

    JsonNode* to_json_node() const;
};

std::string sanitize_monitor_id(const std::string& name, const std::string& fallback = "MONITOR");
std::vector<Monitor> validate_layout(JsonNode* root);
std::vector<Monitor> load_layout_file(const fs::path& path);
std::vector<Monitor> discover_monitors(); // uses Gdk display; falls back to one 1920x1080 monitor

} // namespace lw::engine
