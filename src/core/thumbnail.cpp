#include "thumbnail.h"

#include "json_util.h"

#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace lw::thumb {

static bool run_command(const std::vector<std::string>& args, std::string* stdout_text = nullptr) {
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    gchar* out = nullptr;
    gchar* err = nullptr;
    gint status = 0;
    GError* error = nullptr;
    gboolean ok = g_spawn_sync(nullptr, argv.data(), nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr,
                               stdout_text ? &out : nullptr, &err, &status, &error);
    if (stdout_text && out) *stdout_text = out;
    if (error) g_error_free(error);
    g_free(out);
    g_free(err);
    if (!ok) return false;
    return g_spawn_check_wait_status(status, nullptr);
}

static void type_colors(const std::string& type, double c0[3], double c1[3]) {
    if (type == "video") {
        c0[0] = 0.16; c0[1] = 0.08; c0[2] = 0.30;
        c1[0] = 0.85; c1[1] = 0.25; c1[2] = 0.55;
    } else if (type == "image") {
        c0[0] = 0.05; c0[1] = 0.22; c0[2] = 0.28;
        c1[0] = 0.20; c1[1] = 0.80; c1[2] = 0.66;
    } else if (type == "web") {
        c0[0] = 0.08; c0[1] = 0.15; c0[2] = 0.35;
        c1[0] = 0.35; c1[1] = 0.55; c1[2] = 0.98;
    } else {
        c0[0] = 0.10; c0[1] = 0.12; c0[2] = 0.28;
        c1[0] = 0.48; c1[1] = 0.36; c1[2] = 0.96;
    }
}

bool placeholder_thumbnail(const fs::path& dest, const std::string& title, const std::string& type) {
    std::error_code ec;
    if (!dest.parent_path().empty()) fs::create_directories(dest.parent_path(), ec);
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kWidth, kHeight);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        return false;
    }
    cairo_t* cr = cairo_create(surface);
    double c0[3], c1[3];
    type_colors(type, c0, c1);
    cairo_pattern_t* grad = cairo_pattern_create_linear(0, 0, kWidth, kHeight);
    cairo_pattern_add_color_stop_rgb(grad, 0, c0[0], c0[1], c0[2]);
    cairo_pattern_add_color_stop_rgb(grad, 1, c1[0], c1[1], c1[2]);
    cairo_set_source(cr, grad);
    cairo_paint(cr);
    cairo_pattern_destroy(grad);
    cairo_set_line_width(cr, 2);
    for (int i = 0; i < 5; ++i) {
        cairo_set_source_rgba(cr, 1, 1, 1, 0.10 + i * 0.03);
        cairo_arc(cr, kWidth * 0.80, kHeight * 0.42, 34 + i * 26, 0, 6.283185307);
        cairo_stroke(cr);
    }
    cairo_set_source_rgba(cr, 1, 1, 1, 0.92);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 24);
    std::string label = title.empty() ? "LiveWall" : title;
    if (label.size() > 26) label.resize(26);
    cairo_move_to(cr, 22, 42);
    cairo_show_text(cr, label.c_str());
    cairo_set_font_size(cr, 13);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.72);
    cairo_move_to(cr, 23, 62);
    cairo_show_text(cr, to_upper(type).c_str());
    cairo_set_source_rgba(cr, 1, 1, 1, 0.85);
    cairo_rectangle(cr, 22, kHeight - 34, 70, 5);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.30);
    cairo_rectangle(cr, 98, kHeight - 34, 26, 5);
    cairo_fill(cr);
    cairo_status_t st = cairo_surface_write_to_png(surface, dest.c_str());
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return st == CAIRO_STATUS_SUCCESS;
}

static GdkPixbuf* crop_cover(GdkPixbuf* pix, int width, int height) {
    int pw = gdk_pixbuf_get_width(pix), ph = gdk_pixbuf_get_height(pix);
    if (pw <= 0 || ph <= 0) return nullptr;
    double scale = std::max(static_cast<double>(width) / pw, static_cast<double>(height) / ph);
    int nw = std::max(width, static_cast<int>(std::lround(pw * scale)));
    int nh = std::max(height, static_cast<int>(std::lround(ph * scale)));
    GdkPixbuf* scaled = gdk_pixbuf_scale_simple(pix, nw, nh, GDK_INTERP_BILINEAR);
    if (!scaled) return nullptr;
    GdkPixbuf* crop = gdk_pixbuf_new_subpixbuf(scaled, (nw - width) / 2, (nh - height) / 2, width, height);
    g_object_unref(scaled);
    return crop;
}

std::optional<std::pair<int, int>> image_dimensions(const fs::path& src) {
    GError* err = nullptr;
    GdkPixbuf* pix = gdk_pixbuf_new_from_file(src.c_str(), &err);
    if (!pix) {
        if (err) g_error_free(err);
        return std::nullopt;
    }
    auto dims = std::make_pair(gdk_pixbuf_get_width(pix), gdk_pixbuf_get_height(pix));
    g_object_unref(pix);
    return dims;
}

bool make_image_thumbnail(const fs::path& src, const fs::path& dest, const std::string& type, const std::string& title) {
    std::error_code ec;
    if (!dest.parent_path().empty()) fs::create_directories(dest.parent_path(), ec);
    GError* err = nullptr;
    GdkPixbuf* pix = gdk_pixbuf_new_from_file_at_scale(src.c_str(), kWidth, kHeight, FALSE, &err);
    if (err) {
        g_error_free(err);
        err = nullptr;
    }
    if (pix) {
        GdkPixbuf* out = crop_cover(pix, kWidth, kHeight);
        g_object_unref(pix);
        if (out) {
            gboolean ok = gdk_pixbuf_save(out, dest.c_str(), "png", &err, nullptr);
            if (err) g_error_free(err);
            g_object_unref(out);
            if (ok) return true;
        }
    }
    placeholder_thumbnail(dest, title.empty() ? src.stem().string() : title, type.empty() ? "image" : type);
    return false;
}

VideoInfo probe_video(const fs::path& src) {
    VideoInfo info;
    std::string out;
    if (!run_command({"ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                      "stream=width,height:format=duration", "-of", "json", src.string()}, &out)) {
        return info;
    }
    try {
        JDoc doc = JDoc::parse(out, "ffprobe");
        JsonObject* root = doc.obj();
        JsonArray* streams = jarr(root, "streams");
        if (streams && json_array_get_length(streams) > 0) {
            JsonNode* s = json_array_get_element(streams, 0);
            if (s && JSON_NODE_HOLDS_OBJECT(s)) {
                JsonObject* so = json_node_get_object(s);
                info.width = static_cast<int>(jint(so, "width", 0));
                info.height = static_cast<int>(jint(so, "height", 0));
            }
        }
        JsonObject* fmt = jobj(root, "format");
        if (fmt) info.duration = jdouble(fmt, "duration", 0.0);
    } catch (const Error&) {
        return VideoInfo{};
    }
    return info;
}

bool make_video_thumbnail(const fs::path& src, const fs::path& dest, const std::string& title) {
    std::error_code ec;
    if (!dest.parent_path().empty()) fs::create_directories(dest.parent_path(), ec);
    VideoInfo info = probe_video(src);
    std::string seek = (info.valid() && info.duration > 0 && info.duration < 1.5) ? "0" : "1";
    for (const std::string& at : {seek, std::string("0")}) {
        fs::remove(dest, ec);
        std::string vf = "scale=" + std::to_string(kWidth) + ":" + std::to_string(kHeight) +
                         ":force_original_aspect_ratio=increase,crop=" + std::to_string(kWidth) + ":" + std::to_string(kHeight);
        bool ok = run_command({"ffmpeg", "-y", "-loglevel", "error", "-ss", at, "-i", src.string(),
                               "-frames:v", "1", "-vf", vf, dest.string()});
        if (ok && fs::is_regular_file(dest, ec) && fs::file_size(dest, ec) > 0) return true;
    }
    placeholder_thumbnail(dest, title.empty() ? src.stem().string() : title, "video");
    return false;
}

bool make_thumbnail(const fs::path& src, const fs::path& dest, const std::string& type, const std::string& title) {
    if (type == "video") return make_video_thumbnail(src, dest, title);
    if (type == "image") return make_image_thumbnail(src, dest, type, title);
    return placeholder_thumbnail(dest, title.empty() ? src.stem().string() : title, type);
}

} // namespace lw::thumb
