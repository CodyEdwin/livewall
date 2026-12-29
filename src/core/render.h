// Pure document builders for every wallpaper kind (scene, video, image, web).
// The GTK/WebKit layer lives in engine/view.cpp; everything here is unit-testable.
#pragma once

#include "library.h"

#include <string>

namespace lw::render {

struct RenderSpec {
    std::string kind;       // scene | video | image | web
    std::string mode;       // "html" (load_html) or "uri" (load_uri)
    std::string html;
    std::string uri;
    std::string base_uri;
    bool native_pause = true;
    std::string bootstrap_js;
    std::string title = "LiveWall";
    std::string errors;
};

const std::string& runtime_js();

std::string scene_html(const std::string& scene_json, const std::string& settings_json, const std::string& title);
std::string video_html(const std::string& url, bool muted, const std::string& title = "LiveWall");
std::string image_html(const std::string& url, const std::string& title = "LiveWall");
std::string bootstrap_js(const std::string& settings_json);

// Build a render spec for a library wallpaper. Throws Error on missing/invalid files.
RenderSpec build_spec(const Wallpaper& wall, const std::map<std::string, SettingValue>& stored_settings,
                      int fps = 60, bool mute_video = true);

// Build a scene preview spec (used by the editor). settings_obj may be null.
RenderSpec scene_spec(const std::string& scene_json, JsonObject* settings_obj, const std::string& base_uri,
                      int fps = 60, const std::string& title = "Preview", bool validate = true);

} // namespace lw::render
