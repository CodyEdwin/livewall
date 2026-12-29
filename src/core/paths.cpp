#include "paths.h"

#include <cstdlib>
#include <unistd.h>

namespace lw::paths {

static fs::path env_path(const char* name) {
    const char* v = std::getenv(name);
    if (v && *v) return fs::path(v);
    return {};
}

static fs::path home_dir() {
    const char* h = std::getenv("HOME");
    return h && *h ? fs::path(h) : fs::path("/tmp");
}

fs::path config_dir() {
    if (auto p = env_path("LIVEWALL_CONFIG_DIR"); !p.empty()) return p;
    fs::path base = env_path("XDG_CONFIG_HOME");
    if (base.empty()) base = home_dir() / ".config";
    return base / "livewall";
}

fs::path data_dir() {
    if (auto p = env_path("LIVEWALL_DATA_DIR"); !p.empty()) return p;
    fs::path base = env_path("XDG_DATA_HOME");
    if (base.empty()) base = home_dir() / ".local" / "share";
    return base / "livewall";
}

fs::path user_wallpapers_dir() { return data_dir() / "wallpapers"; }

fs::path cache_dir() {
    if (auto p = env_path("LIVEWALL_CACHE_DIR"); !p.empty()) return p;
    fs::path base = env_path("XDG_CACHE_HOME");
    if (base.empty()) base = home_dir() / ".cache";
    return base / "livewall";
}

fs::path builtin_wallpapers_dir() {
    if (auto p = env_path("LIVEWALL_BUILTIN_DIR"); !p.empty()) return p;
    std::error_code ec;
    std::vector<fs::path> candidates;
    // Prefer the data installed next to the running binary (prefix/bin/../share/livewall).
    char exe_buf[4096];
    ssize_t n = ::readlink("/proc/self/exe", exe_buf, sizeof(exe_buf) - 1);
    if (n > 0) {
        exe_buf[n] = '\0';
        fs::path exe_dir = fs::path(exe_buf).parent_path();
        candidates.push_back(exe_dir.parent_path() / "share" / "livewall" / "wallpapers");
        candidates.push_back(exe_dir.parent_path() / "share" / "livewall" / "wallpapers-builtin");
    }
#ifdef LIVEWALL_SOURCE_DIR
    candidates.push_back(fs::path(LIVEWALL_SOURCE_DIR) / "data" / "wallpapers");
#endif
    candidates.push_back(fs::path("/usr/share/livewall/wallpapers"));
    candidates.push_back(fs::path("/usr/local/share/livewall/wallpapers"));
    candidates.push_back(home_dir() / ".local" / "share" / "livewall" / "wallpapers-builtin");
    for (const auto& c : candidates) {
        if (fs::is_directory(c, ec)) return c;
    }
    return candidates.empty() ? fs::path("/usr/share/livewall/wallpapers") : candidates.front();
}

fs::path runtime_dir() {
    fs::path base = env_path("XDG_RUNTIME_DIR");
    std::error_code ec;
    if (!base.empty() && fs::is_directory(base, ec)) return base;
    return fs::path("/tmp");
}

fs::path socket_path() {
    if (auto p = env_path("LIVEWALL_SOCKET"); !p.empty()) return p;
    return runtime_dir() / ("livewall-" + std::to_string(::getuid()) + ".sock");
}

fs::path log_path() {
    if (auto p = env_path("LIVEWALL_LOG"); !p.empty()) return p;
    return config_dir() / "engine.log";
}

fs::path autostart_file() {
    fs::path base = env_path("XDG_CONFIG_HOME");
    if (base.empty()) base = home_dir() / ".config";
    return base / "autostart" / "livewall.desktop";
}

fs::path data_asset(const std::string& name) {
    if (auto p = env_path("LIVEWALL_DATA_ROOT"); !p.empty()) return p / name;
    std::error_code ec;
    std::vector<fs::path> candidates;
#ifdef LIVEWALL_SOURCE_DIR
    candidates.push_back(fs::path(LIVEWALL_SOURCE_DIR) / "data" / name);
#endif
    candidates.push_back(fs::path("/usr/share/livewall") / name);
    candidates.push_back(fs::path("/usr/local/share/livewall") / name);
    for (const auto& c : candidates) {
        if (fs::exists(c, ec)) return c;
    }
    return candidates.front();
}

} // namespace lw::paths
