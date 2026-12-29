#include "library.h"

#include "paths.h"
#include "scenefmt.h"
#include "thumbnail.h"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fstream>
#include <set>

namespace lw {

namespace {

constexpr std::size_t kMaxVideoBytes = 800ULL * 1024 * 1024;
constexpr std::size_t kMaxImageBytes = 120ULL * 1024 * 1024;
constexpr std::size_t kMaxWebBytes = 350ULL * 1024 * 1024;
constexpr std::size_t kMaxProjectBytes = 256ULL * 1024;
constexpr std::size_t kCopyChunk = 128ULL * 1024;
constexpr std::size_t kDefaultMaxPackageBytes = 400ULL * 1024 * 1024;
constexpr std::size_t kDefaultMaxUncompressed = 350ULL * 1024 * 1024;
constexpr std::size_t kDefaultMaxFiles = 600;

std::size_t g_max_package_bytes = kDefaultMaxPackageBytes;
std::size_t g_max_uncompressed = kDefaultMaxUncompressed;
std::size_t g_max_files = kDefaultMaxFiles;

const std::set<std::string> kVideoExts = {".mp4", ".webm", ".mkv", ".mov", ".m4v", ".avi", ".wmv", ".flv"};
const std::set<std::string> kImageExts = {".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", ".apng", ".avif"};
const std::set<std::string> kHtmlExts = {".html", ".htm"};
const std::set<std::string> kPackageExts = {".livewall", ".zip"};

struct StagingGuard {
    fs::path path;
    bool active = true;
    explicit StagingGuard(fs::path p) : path(std::move(p)) {}
    ~StagingGuard() {
        if (active) {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    }
    void release() { active = false; }
};

std::string clean_title(const std::string& title, const std::string& fallback) {
    std::string raw = title.empty() ? fallback : title;
    std::string out;
    bool space = false;
    for (unsigned char c : raw) {
        if (std::isspace(c)) {
            if (!out.empty()) space = true;
        } else {
            if (space) out.push_back(' ');
            space = false;
            out.push_back(static_cast<char>(c));
        }
    }
    if (out.empty()) out = "Imported Wallpaper";
    if (out.size() > 120) out.resize(120);
    return out;
}

std::optional<fs::path> resolve_inside(const fs::path& root, const std::string& rel) {
    try {
        fs::path candidate = root / rel;
        std::error_code ec;
        if (!fs::exists(candidate, ec)) return std::nullopt;
        fs::path canon = fs::weakly_canonical(candidate, ec);
        if (ec) return std::nullopt;
        if (!path_within(root, canon)) return std::nullopt;
        return candidate;
    } catch (...) {
        return std::nullopt;
    }
}

std::string package_rel(const std::string& raw, bool is_dir) {
    if (raw.empty() || raw.find('\0') != std::string::npos || raw.find('\\') != std::string::npos)
        throw Error("unsafe archive path: " + raw);
    if (raw[0] == '/') throw Error("unsafe archive path: " + raw);
    std::string trimmed = raw;
    while (!trimmed.empty() && trimmed.back() == '/') trimmed.pop_back();
    if (trimmed.empty()) {
        if (is_dir) return "";
        throw Error("unsafe archive path");
    }
    std::vector<std::string> parts;
    std::string cur;
    for (char c : trimmed) {
        if (c == '/') {
            if (cur.empty()) throw Error("unsafe archive path: " + raw);
            parts.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (cur.empty()) throw Error("unsafe archive path: " + raw);
    parts.push_back(cur);
    std::vector<std::string> clean;
    for (const auto& p : parts) {
        if (p == ".") continue;
        if (p == "..") throw Error("unsafe archive path: " + raw);
        clean.push_back(p);
    }
    if (clean.empty()) {
        if (is_dir) return "";
        throw Error("unsafe archive path");
    }
    return safe_relpath(join(clean, "/"), "archive entry");
}

} // namespace

std::size_t Library::max_package_bytes() { return g_max_package_bytes; }
std::size_t Library::max_package_uncompressed() { return g_max_uncompressed; }
std::size_t Library::max_package_files() { return g_max_files; }
void Library::set_limits_for_tests(std::size_t bytes, std::size_t uncompressed, std::size_t files) {
    g_max_package_bytes = bytes;
    g_max_uncompressed = uncompressed;
    g_max_files = files;
}

std::optional<fs::path> Wallpaper::thumbnail_path() const {
    if (project.thumbnail.empty()) return std::nullopt;
    auto p = resolve_inside(root, project.thumbnail);
    if (!p) return std::nullopt;
    std::error_code ec;
    if (!fs::is_regular_file(*p, ec)) return std::nullopt;
    return p;
}

std::map<std::string, SettingValue> Wallpaper::default_settings() const { return setting_defaults(project.settings); }

std::map<std::string, SettingValue> Wallpaper::resolve_settings(const std::map<std::string, SettingValue>& stored) const {
    return normalize_wallpaper_settings(project.settings, stored);
}

JsonNode* Wallpaper::render_settings_json(const std::map<std::string, SettingValue>& stored, int fps) const {
    auto vals = resolve_settings(stored);
    JsonNode* n = jn_object();
    JsonObject* o = json_node_get_object(n);
    for (const auto& [k, v] : vals) j_set_node(o, k.c_str(), setting_value_to_node(v));
    j_set_int(o, "__fps", fps);
    return n;
}

Library::Library(const fs::path& builtin_dir, const fs::path& user_dir)
    : builtin_dir_(builtin_dir.empty() ? paths::builtin_wallpapers_dir() : builtin_dir),
      user_dir_(user_dir.empty() ? paths::user_wallpapers_dir() : user_dir) {
    refresh();
}

void Library::scan_dir(const fs::path& base, bool builtin) {
    std::error_code ec;
    if (!fs::is_directory(base, ec)) return;
    std::vector<fs::path> children;
    for (const auto& entry : fs::directory_iterator(base, ec)) {
        if (ec) break;
        children.push_back(entry.path());
    }
    std::sort(children.begin(), children.end());
    for (const auto& child : children) {
        std::string name = child.filename().string();
        if (starts_with(name, ".")) continue;
        std::error_code ec2;
        if (fs::is_symlink(child, ec2) || !fs::is_directory(child, ec2)) continue;
        try {
            fs::path ppath = child / "project.json";
            std::string text;
            if (!read_file(ppath, text, 1024 * 1024)) throw Error("cannot read project.json");
            JDoc doc = JDoc::parse(text, "project.json");
            Project p = validate_project(doc.obj());
            if (wallpapers_.count(p.id)) throw Error("duplicate wallpaper id '" + p.id + "'");
            auto entry = resolve_inside(child, p.entry);
            if (!entry || !fs::is_regular_file(*entry, ec2)) throw Error("entry file missing: " + p.entry);
            if (!p.thumbnail.empty()) {
                auto thumb = resolve_inside(child, p.thumbnail);
                if (!thumb || !fs::is_regular_file(*thumb, ec2)) p.thumbnail.clear();
            }
            Wallpaper w{p.id, std::move(p), child, builtin};
            wallpapers_[w.id] = std::move(w);
        } catch (const std::exception& exc) {
            errors_.push_back(name + ": " + exc.what());
        }
    }
}

void Library::refresh() {
    wallpapers_.clear();
    errors_.clear();
    scan_dir(builtin_dir_, true);
    scan_dir(user_dir_, false);
}

std::set<std::string> Library::ids() const {
    std::set<std::string> out;
    for (const auto& [id, w] : wallpapers_) out.insert(id);
    return out;
}

const Wallpaper* Library::get(const std::string& id) const {
    auto it = wallpapers_.find(id);
    return it == wallpapers_.end() ? nullptr : &it->second;
}

const Wallpaper& Library::require(const std::string& id) const {
    const Wallpaper* w = get(id);
    if (!w) throw Error("unknown wallpaper: " + id);
    return *w;
}

std::vector<std::string> Library::sorted_ids() const {
    std::vector<std::string> out;
    for (const auto& [id, w] : wallpapers_) out.push_back(id);
    return out;
}

std::vector<const Wallpaper*> Library::list(const std::string& type, const std::string& query) const {
    std::vector<const Wallpaper*> out;
    std::string q = to_lower(trim(query));
    for (const auto& [id, w] : wallpapers_) {
        if (!type.empty() && type != "all" && w.project.type != type) continue;
        if (!q.empty()) {
            std::string hay = to_lower(w.project.title + " " + w.project.author + " " + w.project.description + " " +
                                       w.project.type + " " + join(w.project.tags, " "));
            if (hay.find(q) == std::string::npos) continue;
        }
        out.push_back(&w);
    }
    std::sort(out.begin(), out.end(), [](const Wallpaper* a, const Wallpaper* b) {
        if (a->builtin != b->builtin) return a->builtin;
        std::string at = to_lower(a->project.title), bt = to_lower(b->project.title);
        if (at != bt) return at < bt;
        return a->id < b->id;
    });
    return out;
}

std::vector<const Wallpaper*> Library::available() const {
    std::vector<const Wallpaper*> out;
    for (const auto& [id, w] : wallpapers_) out.push_back(&w);
    std::sort(out.begin(), out.end(), [](const Wallpaper* a, const Wallpaper* b) {
        std::string at = to_lower(a->project.title), bt = to_lower(b->project.title);
        return at == bt ? a->id < b->id : at < bt;
    });
    return out;
}

fs::path Library::new_staging() {
    std::error_code ec;
    fs::create_directories(user_dir_, ec);
    for (int i = 0; i < 100; ++i) {
        fs::path p = user_dir_ / (".import-" + random_hex(8));
        if (fs::create_directory(p, ec)) return p;
    }
    throw Error("cannot create staging directory in " + user_dir_.string());
}

std::string Library::new_id(const std::string& base) {
    refresh();
    std::unordered_set<std::string> existing;
    for (const auto& [id, w] : wallpapers_) existing.insert(id);
    std::error_code ec;
    if (fs::is_directory(user_dir_, ec)) {
        for (const auto& entry : fs::directory_iterator(user_dir_, ec)) {
            existing.insert(entry.path().filename().string());
        }
    }
    return unique_id(base, existing);
}

void Library::copy_file(const fs::path& src, const fs::path& dst, std::size_t limit) const {
    std::error_code ec;
    if (!dst.parent_path().empty()) fs::create_directories(dst.parent_path(), ec);
    std::ifstream in(src, std::ios::binary);
    if (!in) throw Error("cannot read " + src.string());
    std::ofstream out(dst, std::ios::binary | std::ios::trunc);
    if (!out) throw Error("cannot write " + dst.string());
    std::vector<char> buf(kCopyChunk);
    std::size_t total = 0;
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        std::streamsize n = in.gcount();
        if (n <= 0) break;
        total += static_cast<std::size_t>(n);
        if (total > limit) throw Error("file exceeds size limit");
        out.write(buf.data(), n);
    }
    out.flush();
    if (!out) throw Error("failed writing " + dst.string());
}

Wallpaper Library::finish_staging(const fs::path& staging, const std::string& id, Project project) {
    project.id = id;
    std::error_code ec;
    if (!project.thumbnail.empty()) {
        auto t = resolve_inside(staging, project.thumbnail);
        if (!t || !fs::is_regular_file(*t, ec)) project.thumbnail.clear();
    }
    JDoc pdoc = project_to_json(project);
    if (!pdoc.write_file(staging / "project.json", true)) throw Error("cannot write project.json");
    fs::path dest = user_dir_ / id;
    if (fs::exists(dest, ec)) throw Error("wallpaper id already exists: " + id);
    fs::rename(staging, dest, ec);
    if (ec) throw Error("cannot install wallpaper: " + ec.message());
    refresh();
    const Wallpaper* w = get(id);
    if (!w) throw Error("imported wallpaper failed validation");
    return *w;
}

Wallpaper Library::import_video(const fs::path& src, const std::string& title, const std::string& author,
                                const std::string& description) {
    std::error_code ec;
    if (fs::file_size(src, ec) > kMaxVideoBytes) throw Error("video is too large");
    std::string clean = clean_title(title, src.stem().string());
    std::string id = new_id(title.empty() ? src.stem().string() : title);
    fs::path staging = new_staging();
    StagingGuard guard(staging);
    std::string entry = "video" + lower_ext(src);
    copy_file(src, staging / entry, kMaxVideoBytes);
    Project p;
    p.title = clean;
    p.type = "video";
    p.entry = entry;
    p.author = author.empty() ? "You" : author;
    p.description = description;
    p.version = 1;
    p.created_at = iso_time_now();
    auto info = thumb::probe_video(staging / entry);
    if (info.valid()) p.resolution = std::to_string(info.width) + "x" + std::to_string(info.height);
    thumb::make_video_thumbnail(staging / entry, staging / "preview.png", clean);
    if (fs::is_regular_file(staging / "preview.png", ec)) p.thumbnail = "preview.png";
    Wallpaper w = finish_staging(staging, id, std::move(p));
    guard.release();
    return w;
}

Wallpaper Library::import_image(const fs::path& src, const std::string& title, const std::string& author,
                                const std::string& description) {
    std::error_code ec;
    if (fs::file_size(src, ec) > kMaxImageBytes) throw Error("image is too large");
    std::string clean = clean_title(title, src.stem().string());
    std::string id = new_id(title.empty() ? src.stem().string() : title);
    fs::path staging = new_staging();
    StagingGuard guard(staging);
    std::string entry = "image" + lower_ext(src);
    copy_file(src, staging / entry, kMaxImageBytes);
    Project p;
    p.title = clean;
    p.type = "image";
    p.entry = entry;
    p.author = author.empty() ? "You" : author;
    p.description = description;
    p.version = 1;
    p.created_at = iso_time_now();
    auto dims = thumb::image_dimensions(staging / entry);
    if (dims) p.resolution = std::to_string(dims->first) + "x" + std::to_string(dims->second);
    thumb::make_image_thumbnail(staging / entry, staging / "preview.png", "image", clean);
    if (fs::is_regular_file(staging / "preview.png", ec)) p.thumbnail = "preview.png";
    Wallpaper w = finish_staging(staging, id, std::move(p));
    guard.release();
    return w;
}

Wallpaper Library::import_html(const fs::path& src, const std::string& title, const std::string& author,
                               const std::string& description) {
    std::error_code ec;
    if (fs::file_size(src, ec) > g_max_package_bytes) throw Error("HTML file is too large");
    std::string clean = clean_title(title, src.stem().string());
    std::string id = new_id(title.empty() ? src.stem().string() : title);
    fs::path staging = new_staging();
    StagingGuard guard(staging);
    copy_file(src, staging / "index.html", g_max_package_bytes);
    Project p;
    p.title = clean;
    p.type = "web";
    p.entry = "index.html";
    p.author = author.empty() ? "You" : author;
    p.description = description;
    p.version = 1;
    p.created_at = iso_time_now();
    thumb::placeholder_thumbnail(staging / "preview.png", clean, "web");
    if (fs::is_regular_file(staging / "preview.png", ec)) p.thumbnail = "preview.png";
    Wallpaper w = finish_staging(staging, id, std::move(p));
    guard.release();
    return w;
}

void Library::copy_tree_capped(const fs::path& src, const fs::path& dst) const {
    static const std::set<std::string> skip = {".git", "__MACOSX", ".svn", ".hg"};
    std::size_t count = 0, total = 0;
    std::error_code ec;
    fs::recursive_directory_iterator it(src, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        fs::path rel = fs::relative(p, src, ec);
        if (ec) continue;
        std::string name = p.filename().string();
        if (it->is_symlink(ec)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (it->is_directory(ec)) {
            if (skip.count(name)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        if (rel == "project.json" || rel == "preview.png") continue;
        ++count;
        if (count > g_max_files) throw Error("folder has too many files");
        auto sz = fs::file_size(p, ec);
        if (ec) throw Error("cannot stat " + p.string());
        total += static_cast<std::size_t>(sz);
        if (total > g_max_uncompressed) throw Error("folder is too large");
        copy_file(p, dst / rel, g_max_uncompressed);
    }
}

Wallpaper Library::import_folder(const fs::path& path, const std::string& title, const std::string& author,
                                 const std::string& description) {
    std::error_code ec;
    if (!fs::is_directory(path, ec)) throw Error("folder not found: " + path.string());
    if (fs::is_regular_file(path / "project.json", ec)) return import_project_folder(path, title);
    if (!fs::is_regular_file(path / "index.html", ec)) throw Error("folder must contain index.html (or a project.json)");
    std::string clean = clean_title(title, path.filename().string());
    std::string id = new_id(title.empty() ? path.filename().string() : title);
    fs::path staging = new_staging();
    StagingGuard guard(staging);
    copy_tree_capped(path, staging);
    Project p;
    p.title = clean;
    p.type = "web";
    p.entry = "index.html";
    p.author = author.empty() ? "You" : author;
    p.description = description;
    p.version = 1;
    p.created_at = iso_time_now();
    thumb::placeholder_thumbnail(staging / "preview.png", clean, "web");
    if (fs::is_regular_file(staging / "preview.png", ec)) p.thumbnail = "preview.png";
    Wallpaper w = finish_staging(staging, id, std::move(p));
    guard.release();
    return w;
}

Wallpaper Library::import_project_folder(const fs::path& src, const std::string& title) {
    std::error_code ec;
    fs::path staging = new_staging();
    StagingGuard guard(staging);
    static const std::set<std::string> skip = {".git", "__MACOSX", ".svn", ".hg"};
    std::size_t count = 0, total = 0;
    fs::recursive_directory_iterator it(src, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        fs::path rel = fs::relative(p, src, ec);
        if (ec) continue;
        std::string name = p.filename().string();
        if (it->is_symlink(ec)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (it->is_directory(ec)) {
            if (skip.count(name)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        if (count >= g_max_files) throw Error("folder has too many files");
        auto sz = fs::file_size(p, ec);
        if (ec) throw Error("cannot stat " + p.string());
        total += static_cast<std::size_t>(sz);
        if (total > g_max_uncompressed) throw Error("folder is too large");
        if (rel.filename() == "project.json" || rel.filename() == "preview.png") {
            std::error_code ec2;
            if (fs::file_size(p, ec2) > kMaxProjectBytes) throw Error("project file is too large");
        }
        ++count;
        copy_file(p, staging / rel, g_max_uncompressed);
    }
    if (!fs::is_regular_file(staging / "project.json", ec)) throw Error("folder has no project.json");
    Wallpaper w = finalize_package_staging(staging, title);
    guard.release();
    return w;
}

void Library::extract_package(const fs::path& zip, const fs::path& staging) const {
    struct archive* a = archive_read_new();
    archive_read_support_format_zip(a);
    archive_read_support_filter_all(a);
    if (archive_read_open_filename(a, zip.c_str(), 16384) != ARCHIVE_OK) {
        std::string err = archive_error_string(a) ? archive_error_string(a) : "unknown error";
        archive_read_free(a);
        throw Error("not a valid .livewall archive: " + err);
    }
    bool ok = false;
    try {
        struct archive_entry* entry = nullptr;
        std::set<std::string> names;
        std::set<std::string> dirs;
        std::size_t file_count = 0;
        std::size_t declared_total = 0;
        std::size_t written_total = 0;
        std::vector<char> buf(kCopyChunk);
        while (true) {
            int r = archive_read_next_header(a, &entry);
            if (r == ARCHIVE_EOF) break;
            if (r != ARCHIVE_OK) throw Error("corrupt archive: " + std::string(archive_error_string(a) ? archive_error_string(a) : "read error"));
            const char* raw_c = archive_entry_pathname(entry);
            std::string raw = raw_c ? raw_c : "";
            if (starts_with(raw, "__MACOSX/")) {
                archive_read_data_skip(a);
                continue;
            }
            if (archive_entry_is_encrypted(entry)) throw Error("encrypted archives are not supported");
            mode_t ft = archive_entry_filetype(entry);
            bool is_dir = (ft == AE_IFDIR);
            bool is_reg = (ft == AE_IFREG);
            if (ft == AE_IFLNK) throw Error("archive contains a symlink: '" + raw + "'");
            if (!is_dir && !is_reg) throw Error("archive contains an unsupported entry type: '" + raw + "'");
            std::string rel = package_rel(raw, is_dir);
            if (rel.empty()) {
                archive_read_data_skip(a);
                continue;
            }
            if (is_dir) {
                dirs.insert(rel);
                std::error_code ec;
                fs::create_directories(staging / fs::path(rel), ec);
                archive_read_data_skip(a);
                continue;
            }
            if (!names.insert(rel).second) throw Error("duplicate archive entry: '" + rel + "'");
            ++file_count;
            if (file_count > g_max_files) throw Error("archive has too many files");
            la_int64_t declared = archive_entry_size(entry);
            if (declared > 0) {
                declared_total += static_cast<std::size_t>(declared);
                if (declared_total > g_max_uncompressed) throw Error("archive expands beyond the size limit");
            }
            fs::path target = staging / fs::path(rel);
            std::error_code ec;
            fs::create_directories(target.parent_path(), ec);
            std::ofstream out(target, std::ios::binary | std::ios::trunc);
            if (!out) throw Error("cannot write extracted file: " + rel);
            while (true) {
                la_ssize_t n = archive_read_data(a, buf.data(), buf.size());
                if (n < 0) throw Error("failed to extract '" + rel + "': " +
                                       std::string(archive_error_string(a) ? archive_error_string(a) : "read error"));
                if (n == 0) break;
                written_total += static_cast<std::size_t>(n);
                if (written_total > g_max_uncompressed) throw Error("archive expands beyond the size limit");
                out.write(buf.data(), n);
                if (!out) throw Error("failed writing extracted file: " + rel);
            }
            out.flush();
        }
        if (!names.count("project.json")) throw Error("archive is missing project.json");
        ok = true;
    } catch (...) {
        archive_read_free(a);
        throw;
    }
    archive_read_free(a);
    (void)ok;
}

Wallpaper Library::import_package(const fs::path& zip_path, const std::string& title) {
    std::error_code ec;
    if (!fs::is_regular_file(zip_path, ec)) throw Error("package not found: " + zip_path.string());
    if (static_cast<std::size_t>(fs::file_size(zip_path, ec)) > g_max_package_bytes)
        throw Error("package is too large");
    fs::path staging = new_staging();
    StagingGuard guard(staging);
    extract_package(zip_path, staging);
    Wallpaper w = finalize_package_staging(staging, title);
    guard.release();
    return w;
}

Wallpaper Library::finalize_package_staging(const fs::path& staging, const std::string& title_override) {
    std::error_code ec;
    fs::path ppath = staging / "project.json";
    if (!fs::is_regular_file(ppath, ec)) throw Error("package is missing project.json");
    if (static_cast<std::size_t>(fs::file_size(ppath, ec)) > kMaxProjectBytes) throw Error("project.json is too large");
    std::string text;
    if (!read_file(ppath, text, kMaxProjectBytes)) throw Error("cannot read project.json");
    JDoc raw = JDoc::parse(text, "project.json");
    Project project = validate_project(raw.obj(), false);
    if (!title_override.empty()) project.title = clean_title(title_override, project.title);
    auto entry = resolve_inside(staging, project.entry);
    if (!entry || !fs::is_regular_file(*entry, ec)) throw Error("package entry file is missing: " + project.entry);
    refresh();
    std::string raw_id = jstr(raw.obj(), "id");
    std::string seed = !raw_id.empty() ? raw_id : project.title;
    std::string id = new_id(seed);
    if (!project.thumbnail.empty()) {
        auto t = resolve_inside(staging, project.thumbnail);
        if (!t || !fs::is_regular_file(*t, ec)) project.thumbnail.clear();
    }
    if (project.thumbnail.empty()) {
        bool made = false;
        if (project.type == "video") made = thumb::make_video_thumbnail(*entry, staging / "preview.png", project.title);
        else if (project.type == "image") made = thumb::make_image_thumbnail(*entry, staging / "preview.png", "image", project.title);
        else made = thumb::placeholder_thumbnail(staging / "preview.png", project.title, project.type);
        if (made && fs::is_regular_file(staging / "preview.png", ec)) project.thumbnail = "preview.png";
    }
    if (project.created_at.empty()) project.created_at = iso_time_now();
    return finish_staging(staging, id, std::move(project));
}

Wallpaper Library::import_file(const fs::path& path, const std::string& title, const std::string& author,
                               const std::string& description) {
    std::error_code ec;
    if (!fs::exists(path, ec)) throw Error("file not found: " + path.string());
    if (fs::is_directory(path, ec)) return import_folder(path, title, author, description);
    if (!fs::is_regular_file(path, ec)) throw Error("not a regular file: " + path.string());
    std::string ext = lower_ext(path);
    if (kPackageExts.count(ext)) return import_package(path, title);
    if (kVideoExts.count(ext)) return import_video(path, title, author, description);
    if (kImageExts.count(ext)) return import_image(path, title, author, description);
    if (kHtmlExts.count(ext)) return import_html(path, title, author, description);
    throw Error("unsupported file type: " + (ext.empty() ? path.filename().string() : ext));
}

static void zip_write_entry(struct archive* a, const std::string& arcname, const fs::path& file) {
    std::error_code ec;
    auto size = fs::file_size(file, ec);
    if (ec) throw Error("cannot stat " + file.string());
    struct archive_entry* entry = archive_entry_new();
    archive_entry_set_pathname(entry, arcname.c_str());
    archive_entry_set_size(entry, static_cast<la_int64_t>(size));
    archive_entry_set_filetype(entry, AE_IFREG);
    archive_entry_set_perm(entry, 0644);
    archive_entry_set_mtime(entry, std::time(nullptr), 0);
    if (archive_write_header(a, entry) != ARCHIVE_OK) {
        std::string err = archive_error_string(a) ? archive_error_string(a) : "write error";
        archive_entry_free(entry);
        throw Error("cannot write archive: " + err);
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        archive_entry_free(entry);
        throw Error("cannot read " + file.string());
    }
    std::vector<char> buf(kCopyChunk);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        std::streamsize n = in.gcount();
        if (n <= 0) break;
        if (archive_write_data(a, buf.data(), static_cast<std::size_t>(n)) != n) {
            std::string err = archive_error_string(a) ? archive_error_string(a) : "write error";
            archive_entry_free(entry);
            throw Error("cannot write archive: " + err);
        }
    }
    archive_entry_free(entry);
    archive_write_finish_entry(a);
}

static void zip_write_data(struct archive* a, const std::string& arcname, const std::string& data) {
    struct archive_entry* entry = archive_entry_new();
    archive_entry_set_pathname(entry, arcname.c_str());
    archive_entry_set_size(entry, static_cast<la_int64_t>(data.size()));
    archive_entry_set_filetype(entry, AE_IFREG);
    archive_entry_set_perm(entry, 0644);
    archive_entry_set_mtime(entry, std::time(nullptr), 0);
    if (archive_write_header(a, entry) != ARCHIVE_OK || archive_write_data(a, data.data(), data.size()) != static_cast<la_ssize_t>(data.size())) {
        std::string err = archive_error_string(a) ? archive_error_string(a) : "write error";
        archive_entry_free(entry);
        throw Error("cannot write archive: " + err);
    }
    archive_entry_free(entry);
    archive_write_finish_entry(a);
}

fs::path Library::export_package(const std::string& wallpaper_id, const fs::path& dest_in) const {
    const Wallpaper& wall = require(wallpaper_id);
    std::error_code ec;
    fs::path dest = dest_in;
    std::string ext = lower_ext(dest);
    if (fs::is_directory(dest, ec) || (ext != ".livewall" && ext != ".zip")) {
        fs::create_directories(dest, ec);
        dest = dest / (wall.id + ".livewall");
    }
    if (path_within(wall.root, dest)) throw Error("export destination must be outside the wallpaper package");
    fs::create_directories(dest.parent_path(), ec);
    if (ec) throw Error("cannot create export directory: " + ec.message());
    fs::path tmp = dest.parent_path() / ("." + dest.filename().string() + "." + random_hex(6) + ".tmp");
    struct archive* a = archive_write_new();
    archive_write_set_format_zip(a);
    if (archive_write_open_filename(a, tmp.c_str()) != ARCHIVE_OK) {
        std::string err = archive_error_string(a) ? archive_error_string(a) : "open error";
        archive_write_free(a);
        throw Error("cannot write export: " + err);
    }
    try {
        zip_write_data(a, "project.json", project_to_json(wall.project).dump(true) + "\n");
        std::error_code ec2;
        std::vector<fs::path> files;
        fs::recursive_directory_iterator it(wall.root, fs::directory_options::skip_permission_denied, ec2), end;
        for (; !ec2 && it != end; it.increment(ec2)) {
            const fs::path& p = it->path();
            if (it->is_symlink(ec2)) {
                if (it->is_directory(ec2)) it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file(ec2)) continue;
            files.push_back(p);
        }
        std::sort(files.begin(), files.end());
        for (const auto& f : files) {
            std::string rel = fs::relative(f, wall.root, ec2).generic_string();
            if (rel == "project.json") continue;
            zip_write_entry(a, rel, f);
        }
        archive_write_close(a);
        archive_write_free(a);
        a = nullptr;
        if (::rename(tmp.c_str(), dest.c_str()) != 0) throw Error("cannot finalize export: " + std::string(std::strerror(errno)));
        return dest;
    } catch (...) {
        if (a) archive_write_free(a);
        fs::remove(tmp, ec);
        throw;
    }
}

bool Library::remove(const std::string& wallpaper_id) {
    const Wallpaper& wall = require(wallpaper_id);
    if (wall.builtin) throw Error("built-in wallpapers cannot be removed");
    std::error_code ec;
    if (fs::is_symlink(wall.root, ec)) throw Error("refusing to remove a symlinked wallpaper directory");
    if (!path_within(user_dir_, wall.root) || fs::weakly_canonical(wall.root, ec) == fs::weakly_canonical(user_dir_, ec))
        throw Error("refusing to remove a wallpaper outside the user library");
    fs::remove_all(wall.root, ec);
    if (ec) throw Error("failed to remove wallpaper: " + ec.message());
    refresh();
    return true;
}

Wallpaper Library::save_scene(const std::string& scene_json, const std::string& title, const std::string& author,
                              const std::string& description, const std::string& thumbnail_png,
                              const std::map<std::string, fs::path>& asset_paths,
                              const std::vector<SettingDef>& settings) {
    JsonNode* scene = scene::validate_scene_json(scene_json);
    JDoc scene_doc(scene);
    std::string clean = clean_title(title, "Untitled Scene");
    std::string id = new_id(title.empty() ? "Untitled Scene" : title);
    fs::path staging = new_staging();
    StagingGuard guard(staging);
    JsonObject* so = json_node_get_object(scene);
    JsonArray* layers = json_array_get_length(json_node_get_array(json_object_get_member(so, "layers")))
                            ? json_node_get_array(json_object_get_member(so, "layers"))
                            : nullptr;
    if (layers) {
        for (guint i = 0; i < json_array_get_length(layers); ++i) {
            JsonNode* ln = json_array_get_element(layers, i);
            if (!ln || !JSON_NODE_HOLDS_OBJECT(ln)) continue;
            JsonObject* lo = json_node_get_object(ln);
            if (jstr(lo, "type") != "image") continue;
            std::string src = jstr(lo, "src");
            std::string name = jstr(lo, "name", jstr(lo, "id"));
            fs::path dst = staging / fs::path(src);
            auto ap = asset_paths.find(src);
            if (ap != asset_paths.end()) {
                std::error_code ec;
                if (!fs::is_regular_file(ap->second, ec)) throw Error("image layer '" + name + "' is missing its image file");
                copy_file(ap->second, dst, kMaxImageBytes);
            } else {
                std::error_code ec;
                if (!fs::is_regular_file(dst, ec))
                    throw Error("image layer '" + name + "' is missing its image file");
            }
        }
    }
    if (!scene_doc.write_file(staging / "scene.json", true)) throw Error("cannot write scene.json");
    std::error_code ec;
    if (!thumbnail_png.empty()) {
        if (!write_file_atomic(staging / "preview.png", thumbnail_png)) throw Error("cannot write thumbnail");
    }
    if (!fs::is_regular_file(staging / "preview.png", ec)) {
        thumb::placeholder_thumbnail(staging / "preview.png", clean, "scene");
    }
    Project p;
    p.title = clean;
    p.type = "scene";
    p.entry = "scene.json";
    p.author = author.empty() ? "You" : author;
    p.description = description;
    p.version = 1;
    p.created_at = iso_time_now();
    p.settings = settings;
    if (fs::is_regular_file(staging / "preview.png", ec)) p.thumbnail = "preview.png";
    Wallpaper w = finish_staging(staging, id, std::move(p));
    guard.release();
    return w;
}

JsonNode* Library::load_scene_node(const std::string& wallpaper_id) const {
    const Wallpaper& wall = require(wallpaper_id);
    if (wall.project.type != "scene") throw Error(wall.project.title + " is not a scene wallpaper");
    std::string text;
    if (!read_file(wall.entry_path(), text, 8 * 1024 * 1024)) throw Error("cannot read scene file");
    return scene::validate_scene_json(text);
}

} // namespace lw
