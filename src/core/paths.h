// Filesystem locations for LiveWall. All functions read environment variables
// at call time so tests and portable runs can redirect config, data and IPC.
#pragma once

#include "util.h"

namespace lw::paths {

fs::path config_dir();
fs::path data_dir();
fs::path user_wallpapers_dir();
fs::path cache_dir();
fs::path builtin_wallpapers_dir();
fs::path runtime_dir();
fs::path socket_path();
fs::path log_path();
fs::path autostart_file();
fs::path data_asset(const std::string& name); // style.css from source/install data dir

} // namespace lw::paths
