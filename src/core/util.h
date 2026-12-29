// LiveWall core utilities (no GTK dependency).
#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

namespace lw {

namespace fs = std::filesystem;

// General application error carrying a user-facing message.
class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

std::string trim(const std::string& s);
std::string to_lower(std::string s);
std::string to_upper(std::string s);
bool starts_with(const std::string& s, const std::string& prefix);
bool ends_with(const std::string& s, const std::string& suffix);
std::vector<std::string> split(const std::string& s, char delim);
std::string join(const std::vector<std::string>& parts, const std::string& sep);

std::string slugify(const std::string& text, const std::string& fallback = "wallpaper");
bool valid_id(const std::string& id);
std::string unique_id(const std::string& base, const std::unordered_set<std::string>& existing);

std::string iso_time_now();
std::string lower_ext(const fs::path& p);

std::string html_escape(const std::string& s);
std::string file_uri(const fs::path& absolute_path);
std::string base64_encode(const std::string& data);
std::string base64_decode(const std::string& data);
std::string random_hex(std::size_t bytes);
std::string json_string_escape(const std::string& s);

bool read_file(const fs::path& path, std::string& out, std::size_t max_bytes = 64 * 1024 * 1024);
bool write_file_atomic(const fs::path& path, const std::string& data);
bool path_within(const fs::path& root, const fs::path& candidate);
std::string shell_quote(const std::string& s);

} // namespace lw
