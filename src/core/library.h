// Wallpaper library: scanning, importing, exporting and removes wallpaper packages.
// A wallpaper package is a directory with project.json plus assets; .livewall is a zip.
#pragma once

#include "models.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lw {

struct Wallpaper {
    std::string id;
    Project project;
    fs::path root;
    bool builtin = false;

    fs::path entry_path() const { return root / project.entry; }
    std::optional<fs::path> thumbnail_path() const;
    std::map<std::string, SettingValue> resolve_settings(const std::map<std::string, SettingValue>& stored) const;
    std::map<std::string, SettingValue> default_settings() const;
    JsonNode* render_settings_json(const std::map<std::string, SettingValue>& stored, int fps) const;
};

class Library {
public:
    explicit Library(const fs::path& builtin_dir = {}, const fs::path& user_dir = {});

    fs::path builtin_dir() const { return builtin_dir_; }
    fs::path user_dir() const { return user_dir_; }

    void refresh();
    std::set<std::string> ids() const;
    const std::vector<std::string>& errors() const { return errors_; }
    const Wallpaper* get(const std::string& id) const;
    const Wallpaper& require(const std::string& id) const;
    std::vector<const Wallpaper*> list(const std::string& type = "", const std::string& query = "") const;
    std::vector<std::string> sorted_ids() const;
    std::vector<const Wallpaper*> available() const;

    // Imports. All throw lw::Error with a user-facing message on failure.
    Wallpaper import_file(const fs::path& path, const std::string& title = "", const std::string& author = "You",
                          const std::string& description = "");
    Wallpaper import_folder(const fs::path& path, const std::string& title = "", const std::string& author = "You",
                            const std::string& description = "");
    Wallpaper import_package(const fs::path& zip_path, const std::string& title = "");

    fs::path export_package(const std::string& wallpaper_id, const fs::path& dest) const;
    bool remove(const std::string& wallpaper_id);

    // Editor scenes. `scene_json` is validated and normalized before writing.
    Wallpaper save_scene(const std::string& scene_json, const std::string& title, const std::string& author = "You",
                         const std::string& description = "", const std::string& thumbnail_png = "",
                         const std::map<std::string, fs::path>& asset_paths = {},
                         const std::vector<SettingDef>& settings = {});
    JsonNode* load_scene_node(const std::string& wallpaper_id) const;

    // Limit constants (public for tests to override).
    static std::size_t max_package_bytes();
    static std::size_t max_package_uncompressed();
    static std::size_t max_package_files();
    static void set_limits_for_tests(std::size_t max_package_bytes, std::size_t max_uncompressed, std::size_t max_files);

private:
    fs::path builtin_dir_;
    fs::path user_dir_;
    std::map<std::string, Wallpaper> wallpapers_;
    std::vector<std::string> errors_;

    void scan_dir(const fs::path& base, bool builtin);
    std::string new_id(const std::string& base);
    fs::path new_staging();
    Wallpaper finish_staging(const fs::path& staging, const std::string& id, Project project);
    Wallpaper finalize_package_staging(const fs::path& staging, const std::string& title_override);
    void extract_package(const fs::path& zip, const fs::path& staging) const;
    void copy_file(const fs::path& src, const fs::path& dst, std::size_t limit) const;
    void copy_tree_capped(const fs::path& src, const fs::path& dst) const;
    Wallpaper import_video(const fs::path& src, const std::string& title, const std::string& author,
                           const std::string& description);
    Wallpaper import_image(const fs::path& src, const std::string& title, const std::string& author,
                           const std::string& description);
    Wallpaper import_html(const fs::path& src, const std::string& title, const std::string& author,
                          const std::string& description);
    Wallpaper import_project_folder(const fs::path& src, const std::string& title);
};

} // namespace lw
