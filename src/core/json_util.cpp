#include "json_util.h"

#include <cstdio>

namespace lw {

JDoc::JDoc(JsonNode* node, bool take_ownership) : node_(take_ownership ? node : (node ? json_node_copy(node) : nullptr)) {}

JDoc::~JDoc() {
    if (node_) json_node_unref(node_);
}

JDoc::JDoc(JDoc&& other) noexcept : node_(other.node_) { other.node_ = nullptr; }

JDoc& JDoc::operator=(JDoc&& other) noexcept {
    if (this != &other) {
        if (node_) json_node_unref(node_);
        node_ = other.node_;
        other.node_ = nullptr;
    }
    return *this;
}

JsonNode* JDoc::release() {
    JsonNode* n = node_;
    node_ = nullptr;
    return n;
}

JDoc JDoc::parse(const std::string& text, const std::string& context) {
    JsonParser* parser = json_parser_new();
    GError* err = nullptr;
    bool ok = json_parser_load_from_data(parser, text.c_str(), static_cast<gssize>(text.size()), &err);
    if (!ok) {
        std::string msg = err ? err->message : "parse error";
        if (err) g_error_free(err);
        g_object_unref(parser);
        throw Error("invalid " + context + ": " + msg);
    }
    JsonNode* root = json_node_copy(json_parser_get_root(parser));
    g_object_unref(parser);
    if (!root) throw Error("invalid " + context + ": empty document");
    return JDoc(root);
}

JDoc JDoc::parse_file(const fs::path& path, const std::string& context) {
    std::string text;
    if (!read_file(path, text, 8 * 1024 * 1024)) {
        throw Error("cannot read " + context + ": " + path.string());
    }
    return parse(text, context + " (" + path.filename().string() + ")");
}

JDoc JDoc::object() {
    JsonNode* n = json_node_new(JSON_NODE_OBJECT);
    json_node_take_object(n, json_object_new());
    return JDoc(n);
}

JDoc JDoc::array() {
    JsonNode* n = json_node_new(JSON_NODE_ARRAY);
    json_node_take_array(n, json_array_new());
    return JDoc(n);
}

JDoc JDoc::copy_of(JsonNode* node) {
    if (!node) throw Error("cannot copy null JSON node");
    return JDoc(json_node_copy(node));
}

JsonObject* JDoc::obj() const {
    if (!node_ || JSON_NODE_TYPE(node_) != JSON_NODE_OBJECT) throw Error("expected a JSON object");
    return json_node_get_object(node_);
}

JsonArray* JDoc::arr() const {
    if (!node_ || JSON_NODE_TYPE(node_) != JSON_NODE_ARRAY) throw Error("expected a JSON array");
    return json_node_get_array(node_);
}

bool JDoc::is_object() const { return node_ && JSON_NODE_TYPE(node_) == JSON_NODE_OBJECT; }
bool JDoc::is_array() const { return node_ && JSON_NODE_TYPE(node_) == JSON_NODE_ARRAY; }

std::string JDoc::dump(bool pretty) const {
    if (!node_) return "null";
    std::unique_ptr<JsonGenerator, decltype(&g_object_unref)> gen(json_generator_new(), g_object_unref);
    json_generator_set_root(gen.get(), node_);
    json_generator_set_pretty(gen.get(), pretty);
    gchar* data = json_generator_to_data(gen.get(), nullptr);
    std::string out = data ? data : "";
    g_free(data);
    return out;
}

bool JDoc::write_file(const fs::path& path, bool pretty) const { return write_file_atomic(path, dump(pretty) + "\n"); }

bool jhas(JsonObject* o, const char* key) { return o && json_object_has_member(o, key); }

static bool is_null_member(JsonObject* o, const char* key) {
    if (!jhas(o, key)) return true;
    JsonNode* n = json_object_get_member(o, key);
    return !n || JSON_NODE_HOLDS_NULL(n);
}

std::string jstr(JsonObject* o, const char* key, const std::string& def) {
    if (is_null_member(o, key)) return def;
    JsonNode* n = json_object_get_member(o, key);
    if (JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_STRING) return json_node_get_string(n);
    return def;
}

int64_t jint(JsonObject* o, const char* key, int64_t def) {
    if (is_null_member(o, key)) return def;
    JsonNode* n = json_object_get_member(o, key);
    if (JSON_NODE_HOLDS_VALUE(n)) {
        GType t = json_node_get_value_type(n);
        if (t == G_TYPE_INT64) return json_node_get_int(n);
        if (t == G_TYPE_DOUBLE) return static_cast<int64_t>(json_node_get_double(n));
    }
    return def;
}

double jdouble(JsonObject* o, const char* key, double def) {
    if (is_null_member(o, key)) return def;
    JsonNode* n = json_object_get_member(o, key);
    if (JSON_NODE_HOLDS_VALUE(n)) {
        GType t = json_node_get_value_type(n);
        if (t == G_TYPE_DOUBLE) return json_node_get_double(n);
        if (t == G_TYPE_INT64) return static_cast<double>(json_node_get_int(n));
    }
    return def;
}

bool jbool(JsonObject* o, const char* key, bool def) {
    if (is_null_member(o, key)) return def;
    JsonNode* n = json_object_get_member(o, key);
    if (JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_BOOLEAN) return json_node_get_boolean(n);
    return def;
}

std::vector<std::string> jstr_array(JsonObject* o, const char* key) {
    std::vector<std::string> out;
    JsonArray* a = jarr(o, key);
    if (!a) return out;
    guint n = json_array_get_length(a);
    for (guint i = 0; i < n; ++i) {
        JsonNode* item = json_array_get_element(a, i);
        if (item && JSON_NODE_HOLDS_VALUE(item) && json_node_get_value_type(item) == G_TYPE_STRING) {
            out.emplace_back(json_node_get_string(item));
        }
    }
    return out;
}

JsonArray* jarr(JsonObject* o, const char* key) {
    if (is_null_member(o, key)) return nullptr;
    JsonNode* n = json_object_get_member(o, key);
    return (n && JSON_NODE_HOLDS_ARRAY(n)) ? json_node_get_array(n) : nullptr;
}

JsonObject* jobj(JsonObject* o, const char* key) {
    if (is_null_member(o, key)) return nullptr;
    JsonNode* n = json_object_get_member(o, key);
    return (n && JSON_NODE_HOLDS_OBJECT(n)) ? json_node_get_object(n) : nullptr;
}

JsonNode* jn_string(const std::string& s) {
    JsonNode* n = json_node_new(JSON_NODE_VALUE);
    json_node_set_string(n, s.c_str());
    return n;
}
JsonNode* jn_int(int64_t v) { JsonNode* n = json_node_new(JSON_NODE_VALUE); json_node_set_int(n, v); return n; }
JsonNode* jn_double(double v) { JsonNode* n = json_node_new(JSON_NODE_VALUE); json_node_set_double(n, v); return n; }
JsonNode* jn_bool(bool v) { JsonNode* n = json_node_new(JSON_NODE_VALUE); json_node_set_boolean(n, v); return n; }

JsonNode* jn_object() {
    JsonNode* n = json_node_new(JSON_NODE_OBJECT);
    json_node_take_object(n, json_object_new());
    return n;
}
JsonNode* jn_array() {
    JsonNode* n = json_node_new(JSON_NODE_ARRAY);
    json_node_take_array(n, json_array_new());
    return n;
}
JsonNode* jn_str_array(const std::vector<std::string>& items) {
    JsonNode* n = jn_array();
    JsonArray* a = json_node_get_array(n);
    for (const auto& s : items) json_array_add_string_element(a, s.c_str());
    return n;
}
JsonNode* jn_int_array(const std::vector<int64_t>& items) {
    JsonNode* n = jn_array();
    JsonArray* a = json_node_get_array(n);
    for (int64_t v : items) json_array_add_int_element(a, v);
    return n;
}

void j_set_string(JsonObject* o, const char* key, const std::string& v) { json_object_set_string_member(o, key, v.c_str()); }
void j_set_int(JsonObject* o, const char* key, int64_t v) { json_object_set_int_member(o, key, v); }
void j_set_double(JsonObject* o, const char* key, double v) { json_object_set_double_member(o, key, v); }
void j_set_bool(JsonObject* o, const char* key, bool v) { json_object_set_boolean_member(o, key, v); }
void j_set_null(JsonObject* o, const char* key) { json_object_set_null_member(o, key); }
void j_set_node(JsonObject* o, const char* key, JsonNode* owned_node) { json_object_set_member(o, key, owned_node); }
void j_arr_add_string(JsonArray* a, const std::string& v) { json_array_add_string_element(a, v.c_str()); }
void j_arr_add_int(JsonArray* a, int64_t v) { json_array_add_int_element(a, v); }
void j_arr_add_node(JsonArray* a, JsonNode* owned_node) { json_array_add_element(a, owned_node); }

std::string json_for_script(const std::string& json) {
    std::string out;
    out.reserve(json.size() + 16);
    for (char c : json) {
        switch (c) {
            case '<': out += "\\u003c"; break;
            case '>': out += "\\u003e"; break;
            case '&': out += "\\u0026"; break;
            case '\xE2': out.push_back(c); break; // U+2028/2029 left as-is; harmless in modern WebKit
            default: out.push_back(c);
        }
    }
    return out;
}

} // namespace lw
