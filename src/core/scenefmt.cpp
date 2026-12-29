#include "scenefmt.h"

#include "models.h"

#include <cmath>
#include <map>
#include <regex>
#include <set>

namespace lw::scene {

const char* const kLayerTypes[5] = {"image", "text", "shape", "particles", "clock"};
const char* const kShapeTypes[5] = {"rect", "circle", "ring", "triangle", "line"};
const char* const kAnimationTypes[6] = {"none", "float", "sway", "pulse", "spin", "orbit"};

static const char* HEX_RE = "^#[0-9a-fA-F]{3,8}$";
static const char* DYN_RE = "^\\$[A-Za-z_][A-Za-z0-9_-]{0,31}$";
static const char* LAYER_ID_RE = "^[A-Za-z0-9][A-Za-z0-9_-]{0,63}$";

static bool matches(const char* pattern, const std::string& s) {
    std::regex re(pattern);
    return std::regex_match(s, re);
}

static bool is_dyn(JsonNode* n) {
    return n && JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_STRING &&
           matches(DYN_RE, json_node_get_string(n));
}

static bool is_number(JsonNode* n, double& out) {
    if (!n || !JSON_NODE_HOLDS_VALUE(n)) return false;
    GType t = json_node_get_value_type(n);
    if (t == G_TYPE_INT64) { out = static_cast<double>(json_node_get_int(n)); return true; }
    if (t == G_TYPE_DOUBLE) { out = json_node_get_double(n); return std::isfinite(out); }
    return false;
}

static JsonNode* member(JsonObject* o, const char* key) {
    if (!o || !json_object_has_member(o, key)) return nullptr;
    JsonNode* n = json_object_get_member(o, key);
    if (n && JSON_NODE_HOLDS_NULL(n)) return nullptr;
    return n;
}

// number or "$setting" reference, clamped
static JsonNode* num_dyn(JsonObject* o, const char* key, double def, double lo, double hi, const std::string& field) {
    JsonNode* n = member(o, key);
    if (!n) return jn_double(def);
    if (is_dyn(n)) return jn_string(json_node_get_string(n));
    double v = 0;
    if (!is_number(n, v)) throw Error(field + " must be a number");
    v = std::min(hi, std::max(lo, v));
    return jn_double(v);
}

static int64_t int_field(JsonObject* o, const char* key, int64_t def, int64_t lo, int64_t hi, const std::string& field) {
    JsonNode* n = member(o, key);
    if (!n) return def;
    double v = 0;
    if (!is_number(n, v)) throw Error(field + " must be an integer");
    double iv = std::floor(v);
    if (iv < lo) iv = static_cast<double>(lo);
    if (iv > hi) iv = static_cast<double>(hi);
    return static_cast<int64_t>(iv);
}

static bool bool_field(JsonObject* o, const char* key, bool def) {
    JsonNode* n = member(o, key);
    if (n && JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_BOOLEAN) return json_node_get_boolean(n);
    return def;
}

static std::string text_field(JsonObject* o, const char* key, const std::string& def, const std::string& field,
                              std::size_t max_len, bool required_nonempty = false) {
    JsonNode* n = member(o, key);
    if (!n) {
        if (required_nonempty) throw Error(field + " is required");
        return def;
    }
    if (!JSON_NODE_HOLDS_VALUE(n) || json_node_get_value_type(n) != G_TYPE_STRING)
        throw Error(field + " must be a string");
    std::string s = json_node_get_string(n);
    if (s.size() > max_len) s.resize(max_len);
    if (required_nonempty && s.empty()) throw Error(field + " must not be empty");
    return s;
}

static std::string color_field(JsonObject* o, const char* key, const std::string& def, const std::string& field) {
    JsonNode* n = member(o, key);
    if (!n) return def;
    if (JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_STRING) {
        std::string s = json_node_get_string(n);
        if (matches(HEX_RE, s) || matches(DYN_RE, s)) return s;
    }
    throw Error(field + " must be #rgb/#rrggbb (or a $setting reference)");
}

static JsonNode* validate_animation(JsonNode* raw, const std::string& field) {
    JsonObject* o = (raw && JSON_NODE_HOLDS_OBJECT(raw)) ? json_node_get_object(raw) : nullptr;
    std::string type = "none";
    if (o) type = text_field(o, "type", "none", field + ".type", 20);
    static const std::set<std::string> allowed = {"none", "float", "sway", "pulse", "spin", "orbit"};
    if (!allowed.count(type)) throw Error(field + ".type must be one of none,float,sway,pulse,spin,orbit");
    double def_amount = 20.0;
    if (type == "pulse") def_amount = 0.08;
    else if (type == "spin") def_amount = 12.0;
    else if (type == "orbit") def_amount = 30.0;
    else if (type == "none") def_amount = 0.0;
    JsonNode* out = jn_object();
    JsonObject* oo = json_node_get_object(out);
    j_set_string(oo, "type", type);
    j_set_node(oo, "amount", num_dyn(o, "amount", def_amount, -10000, 10000, field + ".amount"));
    j_set_node(oo, "speed", num_dyn(o, "speed", 1.0, 0.0, 50.0, field + ".speed"));
    j_set_node(oo, "phase", num_dyn(o, "phase", 0.0, 0.0, 1.0, field + ".phase"));
    return out;
}

static JsonNode* validate_layer(JsonObject* raw, int index) {
    if (!raw) throw Error("layer must be an object");
    std::string field = "layer[" + std::to_string(index) + "]";
    std::string type = text_field(raw, "type", "", field + ".type", 20, true);
    static const std::set<std::string> types = {"image", "text", "shape", "particles", "clock"};
    if (!types.count(type)) throw Error(field + ": unsupported type " + type);
    std::string id = text_field(raw, "id", "layer-" + std::to_string(index + 1), field + ".id", 64);
    if (!matches(LAYER_ID_RE, id)) throw Error(field + ".id is invalid");
    std::string default_name = type;
    default_name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(default_name[0])));
    std::string name = text_field(raw, "name", default_name, field + ".name", 60);
    if (name.empty()) name = default_name;
    JsonNode* out = jn_object();
    JsonObject* o = json_node_get_object(out);
    j_set_string(o, "id", id);
    j_set_string(o, "type", type);
    j_set_string(o, "name", name);
    j_set_node(o, "x", num_dyn(raw, "x", 960.0, -20000, 20000, field + ".x"));
    j_set_node(o, "y", num_dyn(raw, "y", 540.0, -20000, 20000, field + ".y"));
    j_set_node(o, "opacity", num_dyn(raw, "opacity", 1.0, 0.0, 1.0, field + ".opacity"));
    j_set_node(o, "rotation", num_dyn(raw, "rotation", 0.0, -36000, 36000, field + ".rotation"));
    j_set_bool(o, "visible", bool_field(raw, "visible", true));
    j_set_node(o, "parallax", num_dyn(raw, "parallax", 0.0, -5.0, 5.0, field + ".parallax"));
    j_set_node(o, "animation", validate_animation(member(raw, "animation"), field + ".animation"));

    if (type == "image") {
        std::string src = text_field(raw, "src", "", field + ".src", 500, true);
        j_set_string(o, "src", safe_relpath(src, field + ".src"));
        j_set_node(o, "width", num_dyn(raw, "width", 800.0, 1, 20000, field + ".width"));
        j_set_node(o, "height", num_dyn(raw, "height", 450.0, 1, 20000, field + ".height"));
        std::string fit = text_field(raw, "fit", "stretch", field + ".fit", 20);
        if (fit != "stretch" && fit != "contain" && fit != "cover") fit = "stretch";
        j_set_string(o, "fit", fit);
    } else if (type == "text") {
        j_set_string(o, "text", text_field(raw, "text", "Text", field + ".text", 300));
        j_set_node(o, "size", num_dyn(raw, "size", 64.0, 4, 800, field + ".size"));
        j_set_string(o, "color", color_field(raw, "color", "#ffffff", field + ".color"));
        std::string font = text_field(raw, "font", "sans-serif", field + ".font", 80);
        j_set_string(o, "font", font.empty() ? "sans-serif" : font);
        JsonNode* wn = member(raw, "weight");
        JsonNode* weight_out = nullptr;
        if (wn && JSON_NODE_HOLDS_VALUE(wn) && json_node_get_value_type(wn) == G_TYPE_STRING) {
            std::string w = json_node_get_string(wn);
            if (w == "normal" || w == "bold") weight_out = jn_string(w);
        }
        if (!weight_out) weight_out = jn_int(int_field(raw, "weight", 600, 100, 900, field + ".weight"));
        j_set_node(o, "weight", weight_out);
        std::string align = text_field(raw, "align", "center", field + ".align", 20);
        if (align != "left" && align != "center" && align != "right") align = "center";
        j_set_string(o, "align", align);
        j_set_bool(o, "shadow", bool_field(raw, "shadow", false));
    } else if (type == "shape") {
        std::string shape = text_field(raw, "shape", "rect", field + ".shape", 20);
        static const std::set<std::string> shapes = {"rect", "circle", "ring", "triangle", "line"};
        if (!shapes.count(shape)) throw Error(field + ".shape must be one of rect,circle,ring,triangle,line");
        j_set_string(o, "shape", shape);
        j_set_node(o, "width", num_dyn(raw, "width", 300.0, 1, 20000, field + ".width"));
        j_set_node(o, "height", num_dyn(raw, "height", 160.0, 1, 20000, field + ".height"));
        j_set_string(o, "color", color_field(raw, "color", "#7c5cff", field + ".color"));
        JsonNode* grad = member(raw, "gradient");
        if (grad) {
            if (!JSON_NODE_HOLDS_ARRAY(grad) || json_array_get_length(json_node_get_array(grad)) != 2)
                throw Error(field + ".gradient must contain two colors");
            JsonArray* ga = json_node_get_array(grad);
            JsonNode* g0 = json_array_get_element(ga, 0);
            JsonNode* g1 = json_array_get_element(ga, 1);
            auto norm_c = [&](JsonNode* c, const char* def) -> std::string {
                if (c && JSON_NODE_HOLDS_VALUE(c) && json_node_get_value_type(c) == G_TYPE_STRING) {
                    std::string s = json_node_get_string(c);
                    if (matches(HEX_RE, s) || matches(DYN_RE, s)) return s;
                }
                throw Error(field + ".gradient entries must be colors");
            };
            JsonNode* garr = jn_array();
            j_arr_add_string(json_node_get_array(garr), norm_c(g0, "#7c5cff"));
            j_arr_add_string(json_node_get_array(garr), norm_c(g1, "#22d3ee"));
            j_set_node(o, "gradient", garr);
            j_set_node(o, "gradientAngle", num_dyn(raw, "gradientAngle", 180.0, -3600, 3600, field + ".gradientAngle"));
        }
        j_set_node(o, "radius", num_dyn(raw, "radius", 24.0, 0, 20000, field + ".radius"));
        j_set_node(o, "strokeWidth", num_dyn(raw, "strokeWidth", 12.0, 0, 5000, field + ".strokeWidth"));
    } else if (type == "particles") {
        j_set_node(o, "width", num_dyn(raw, "width", 1920.0, 50, 20000, field + ".width"));
        j_set_node(o, "height", num_dyn(raw, "height", 1080.0, 50, 20000, field + ".height"));
        j_set_int(o, "count", int_field(raw, "count", 80, 1, 2000, field + ".count"));
        j_set_string(o, "color", color_field(raw, "color", "#ffffff", field + ".color"));
        JsonNode* colors = member(raw, "colors");
        if (colors) {
            if (!JSON_NODE_HOLDS_ARRAY(colors) || json_array_get_length(json_node_get_array(colors)) < 1 ||
                json_array_get_length(json_node_get_array(colors)) > 12)
                throw Error(field + ".colors must be a list of 1-12 colors");
            JsonArray* ca = json_node_get_array(colors);
            JsonNode* carr = jn_array();
            for (guint i = 0; i < json_array_get_length(ca); ++i) {
                JsonNode* c = json_array_get_element(ca, i);
                if (!c || !JSON_NODE_HOLDS_VALUE(c) || json_node_get_value_type(c) != G_TYPE_STRING)
                    throw Error(field + ".colors entries must be colors");
                std::string cs = json_node_get_string(c);
                if (!matches(HEX_RE, cs) && !matches(DYN_RE, cs)) throw Error(field + ".colors entries must be colors");
                j_arr_add_string(json_node_get_array(carr), cs);
            }
            j_set_node(o, "colors", carr);
        }
        j_set_node(o, "size", num_dyn(raw, "size", 3.0, 0.2, 500, field + ".size"));
        j_set_node(o, "speed", num_dyn(raw, "speed", 20.0, -5000, 5000, field + ".speed"));
        j_set_node(o, "drift", num_dyn(raw, "drift", 20.0, 0, 5000, field + ".drift"));
        j_set_node(o, "direction", num_dyn(raw, "direction", 90.0, -3600, 3600, field + ".direction"));
        j_set_node(o, "spread", num_dyn(raw, "spread", 180.0, 0, 360, field + ".spread"));
        j_set_node(o, "gravity", num_dyn(raw, "gravity", 0.0, -500, 500, field + ".gravity"));
        j_set_bool(o, "twinkle", bool_field(raw, "twinkle", false));
        j_set_node(o, "blur", num_dyn(raw, "blur", 0.0, 0, 200, field + ".blur"));
        j_set_int(o, "seed", int_field(raw, "seed", 1, 0, 2147483647LL, field + ".seed"));
    } else if (type == "clock") {
        JsonNode* wn = num_dyn(raw, "width", 360.0, 20, 4000, field + ".width");
        double wv = 360.0;
        is_number(wn, wv);
        j_set_node(o, "width", wn);
        JsonNode* hn = member(raw, "height");
        j_set_node(o, "height", hn ? num_dyn(raw, "height", wv, 20, 4000, field + ".height") : jn_double(wv));
        j_set_string(o, "color", color_field(raw, "color", "#ffffff", field + ".color"));
        j_set_string(o, "faceColor", color_field(raw, "faceColor", "#0b1026cc", field + ".faceColor"));
        j_set_bool(o, "showSeconds", bool_field(raw, "showSeconds", true));
    }
    return out;
}

JsonNode* validate_scene_node(JsonObject* raw) {
    if (!raw) throw Error("scene must be a JSON object");
    std::string background = color_field(raw, "background", "#0b1026", "background");
    JsonNode* layers_raw = member(raw, "layers");
    if (layers_raw && !JSON_NODE_HOLDS_ARRAY(layers_raw)) throw Error("layers must be a list");
    JsonArray* la = layers_raw ? json_node_get_array(layers_raw) : nullptr;
    guint n = la ? json_array_get_length(la) : 0;
    if (n > 200) throw Error("too many layers (max 200)");
    JsonNode* out = jn_object();
    JsonObject* o = json_node_get_object(out);
    j_set_int(o, "version", 1);
    j_set_string(o, "background", background);
    JsonNode* out_layers = jn_array();
    JsonArray* ola = json_node_get_array(out_layers);
    std::set<std::string> ids;
    for (guint i = 0; i < n; ++i) {
        JsonNode* item = json_array_get_element(la, i);
        if (!item || !JSON_NODE_HOLDS_OBJECT(item)) throw Error("layer must be an object");
        JsonNode* layer = validate_layer(json_node_get_object(item), static_cast<int>(i));
        std::string id = json_object_get_string_member(json_node_get_object(layer), "id");
        if (ids.count(id)) throw Error("layer ids must be unique");
        ids.insert(id);
        j_arr_add_node(ola, layer);
    }
    j_set_node(o, "layers", out_layers);
    JsonNode* cw = member(raw, "canvasWidth");
    JsonNode* ch = member(raw, "canvasHeight");
    double v = 0;
    if (is_number(cw, v) && v >= 1 && v <= 20000) j_set_int(o, "canvasWidth", static_cast<int64_t>(v));
    if (is_number(ch, v) && v >= 1 && v <= 20000) j_set_int(o, "canvasHeight", static_cast<int64_t>(v));
    return out;
}

JsonNode* validate_scene_json(const std::string& json_text) {
    JDoc doc = JDoc::parse(json_text, "scene");
    if (!doc.is_object()) throw Error("scene must be a JSON object");
    return validate_scene_node(doc.obj());
}

std::string scene_to_string(JsonNode* scene, bool pretty) {
    JDoc d(json_node_copy(scene));
    return d.dump(pretty);
}

JsonNode* new_layer_node(const std::string& type, int index) {
    JDoc raw = JDoc::object();
    JsonObject* r = raw.obj();
    std::string id = type + "-" + std::to_string(index + 1);
    j_set_string(r, "id", id);
    j_set_string(r, "type", type);
    static const std::map<std::string, std::string> names = {
        {"image", "Image"}, {"text", "Text"}, {"shape", "Shape"}, {"particles", "Particles"}, {"clock", "Clock"}};
    auto it = names.find(type);
    if (it == names.end()) throw Error("unsupported layer type: " + type);
    j_set_string(r, "name", it->second);
    if (type == "image") {
        j_set_string(r, "src", "assets/image.png");
        j_set_double(r, "x", 960); j_set_double(r, "y", 540);
        j_set_double(r, "width", 640); j_set_double(r, "height", 360);
        j_set_string(r, "fit", "cover");
    } else if (type == "text") {
        j_set_string(r, "text", "LiveWall");
        j_set_double(r, "x", 960); j_set_double(r, "y", 540);
        j_set_double(r, "size", 96); j_set_string(r, "color", "#ffffff");
        j_set_string(r, "font", "sans-serif"); j_set_int(r, "weight", 700);
        j_set_string(r, "align", "center"); j_set_bool(r, "shadow", true);
    } else if (type == "shape") {
        j_set_string(r, "shape", "rect");
        j_set_double(r, "x", 960); j_set_double(r, "y", 540);
        j_set_double(r, "width", 420); j_set_double(r, "height", 240);
        j_set_string(r, "color", "#7c5cff"); j_set_double(r, "radius", 28);
    } else if (type == "particles") {
        j_set_double(r, "x", 960); j_set_double(r, "y", 540);
        j_set_double(r, "width", 1920); j_set_double(r, "height", 1080);
        j_set_int(r, "count", 90); j_set_string(r, "color", "#ffffff");
        j_set_double(r, "size", 3.0); j_set_double(r, "speed", 18);
        j_set_double(r, "drift", 24); j_set_double(r, "direction", 90); j_set_double(r, "spread", 360);
        j_set_double(r, "gravity", 0); j_set_bool(r, "twinkle", true); j_set_double(r, "blur", 0);
        j_set_int(r, "seed", 7);
    } else if (type == "clock") {
        j_set_double(r, "x", 960); j_set_double(r, "y", 540);
        j_set_double(r, "width", 360); j_set_double(r, "height", 360);
        j_set_string(r, "color", "#ffffff"); j_set_string(r, "faceColor", "#0b1026cc");
        j_set_bool(r, "showSeconds", true);
    }
    return validate_layer(r, index);
}

JsonNode* new_scene_node() {
    JDoc raw = JDoc::parse(R"JSON({
      "version": 1,
      "background": "#0b1026",
      "layers": [
        {"id":"backdrop","name":"Backdrop Gradient","type":"shape","shape":"rect","x":960,"y":540,"width":1920,"height":1080,"radius":0,"color":"#7c5cff","gradient":["#0f172a","#312e81"],"gradientAngle":135},
        {"id":"stars","name":"Stars","type":"particles","count":80,"color":"#cfe3ff","size":2.6,"speed":10,"drift":18,"direction":90,"spread":180,"twinkle":true,"seed":11,"blur":4},
        {"id":"title","name":"Title","type":"text","text":"LiveWall","x":960,"y":340,"size":150,"weight":800,"color":"#ffffff","shadow":true,"animation":{"type":"float","amount":8,"speed":0.4,"phase":0}},
        {"id":"clock","name":"Clock","type":"clock","x":960,"y":700,"width":300,"height":300,"faceColor":"#0b1026aa"}
      ]
    })JSON", "scene");
    return validate_scene_node(raw.obj());
}

} // namespace lw::scene
