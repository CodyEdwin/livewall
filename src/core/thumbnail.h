// Thumbnail and media probing helpers (ffmpeg, GdkPixbuf, cairo).
#pragma once

#include "util.h"

#include <optional>
#include <string>

namespace lw::thumb {

constexpr int kWidth = 480;
constexpr int kHeight = 270;

struct VideoInfo {
    int width = 0;
    int height = 0;
    double duration = 0.0;
    bool valid() const { return width > 0 && height > 0; }
};

std::optional<std::pair<int, int>> image_dimensions(const fs::path& src);
VideoInfo probe_video(const fs::path& src);

bool placeholder_thumbnail(const fs::path& dest, const std::string& title, const std::string& type);
bool make_image_thumbnail(const fs::path& src, const fs::path& dest, const std::string& type = "image",
                          const std::string& title = "");
bool make_video_thumbnail(const fs::path& src, const fs::path& dest, const std::string& title = "");
bool make_thumbnail(const fs::path& src, const fs::path& dest, const std::string& type, const std::string& title);

} // namespace lw::thumb
