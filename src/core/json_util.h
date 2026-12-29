// Thin RAII helpers around json-glib used across core, engine, daemon and UI.
#pragma once

#include "util.h"

#include <json-glib/json-glib.h>

#include <memory>
#include <string>
#include <vector>

namespace lw {

// Owns a JsonNode tree. Move-only.
class JDoc {
public:
    JDoc() = default;
    explicit JDoc(JsonNode* node, bool take_ownership = true);
    ~JDoc();
    JDoc(const JDoc&) = delete;
    JDoc& operator=(const JDoc&) = delete;
    JDoc(JDoc&& other) noexcept;
    JDoc& operator=(JDoc&& other) noexcept;

    static JDoc parse(const std::string& text, const std::string& context = "JSON");
    static JDoc parse_file(const fs::path& path, const std::string& context = "JSON");
    static JDoc object();
    static JDoc array();
    static JDoc copy_of(JsonNode* node);

    JsonNode* root() const { return node_; }
    JsonNode* release();
    JsonObject* obj() const;   // throws Error if root is not an object
    JsonArray* arr() const;    // throws Error if root is not an array
    bool is_object() const;
    bool is_array() const;
    std::string dump(bool pretty = false) const;
    bool write_file(const fs::path& path, bool pretty = true) const;

private:
    JsonNode* node_ = nullptr;
};

// Read helpers for objects (return defaults when missing or of the wrong type).
bool jhas(JsonObject* o, const char* key);
std::string jstr(JsonObject* o, const char* key, const std::string& def = "");
int64_t jint(JsonObject* o, const char* key, int64_t def = 0);
double jdouble(JsonObject* o, const char* key, double def = 0.0);
bool jbool(JsonObject* o, const char* key, bool def = false);
std::vector<std::string> jstr_array(JsonObject* o, const char* key);
JsonArray* jarr(JsonObject* o, const char* key);       // borrowed, may be null
JsonObject* jobj(JsonObject* o, const char* key);      // borrowed, may be null

// Node builders. Functions returning JsonNode* return a new owned reference.
JsonNode* jn_string(const std::string& s);
JsonNode* jn_int(int64_t v);
JsonNode* jn_double(double v);
JsonNode* jn_bool(bool v);
JsonNode* jn_object();
JsonNode* jn_array();
JsonNode* jn_str_array(const std::vector<std::string>& items);
JsonNode* jn_int_array(const std::vector<int64_t>& items);

void j_set_string(JsonObject* o, const char* key, const std::string& v);
void j_set_int(JsonObject* o, const char* key, int64_t v);
void j_set_double(JsonObject* o, const char* key, double v);
void j_set_bool(JsonObject* o, const char* key, bool v);
void j_set_null(JsonObject* o, const char* key);
void j_set_node(JsonObject* o, const char* key, JsonNode* owned_node);
void j_arr_add_string(JsonArray* a, const std::string& v);
void j_arr_add_int(JsonArray* a, int64_t v);
void j_arr_add_node(JsonArray* a, JsonNode* owned_node);

// Compact JSON escaping that is also safe inside inline <script> blocks.
std::string json_for_script(const std::string& json);

} // namespace lw
