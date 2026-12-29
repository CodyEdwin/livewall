// Validation and defaults for LiveWall scene documents (scene.json).
// Scenes are rendered by data/runtime.js on a 1920x1080 logical canvas.
#pragma once

#include "json_util.h"

#include <string>
#include <vector>

namespace lw::scene {

extern const char* const kLayerTypes[5];
extern const char* const kShapeTypes[5];
extern const char* const kAnimationTypes[6];

// Validate and normalize a scene object into a new owned JsonNode (object).
JsonNode* validate_scene_node(JsonObject* raw);
// Parse JSON text and validate/normalize it.
JsonNode* validate_scene_json(const std::string& json_text);
// Validate an already parsed document; throws Error on failure.
std::string scene_to_string(JsonNode* scene, bool pretty = false);

// Default objects used by the editor.
JsonNode* new_layer_node(const std::string& type, int index);
JsonNode* new_scene_node();

} // namespace lw::scene
