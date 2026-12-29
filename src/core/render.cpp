#include "render.h"

#include "generated/assets.inc"
#include "json_util.h"
#include "scenefmt.h"
#include "util.h"

namespace lw::render {

namespace {

const char* kBaseStyle =
    "html,body{margin:0;padding:0;width:100%;height:100%;overflow:hidden;background:#000;}"
    "*{box-sizing:border-box;}";

std::string root_uri(const Wallpaper& wall) {
    std::string u = file_uri(wall.root);
    if (u.empty() || u.back() != '/') u.push_back('/');
    return u;
}

std::string entry_uri(const Wallpaper& wall) {
    std::error_code ec;
    fs::path p = wall.entry_path();
    if (!fs::is_regular_file(p, ec)) throw Error("entry file not found: " + wall.project.entry);
    return file_uri(p);
}

std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    std::size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

const char* kVideoTemplate = R"HTML(<!doctype html><html><head><meta charset="utf-8"><title>__TITLE__</title><style>
html,body{margin:0;padding:0;width:100%;height:100%;overflow:hidden;background:#000;}
video{display:block;position:fixed;left:0;top:0;width:100vw;height:100vh;object-fit:cover;background:#000;}
</style></head><body>
<video id="v" src="__URL__" autoplay loop muted playsinline preload="auto"></video>
<script>
(function(){
  var v = document.getElementById('v');
  var errors = [];
  var paused = false;
  var retries = 0;
  window.__livewallErrors = errors;
  function tryPlay(){ try { var p = v.play(); if (p && p.catch) p.catch(function(){}); } catch (e) {} }
  v.addEventListener('error', function(){ errors.push('video error ' + (v.error ? v.error.code : 'unknown')); });
  v.addEventListener('canplay', function(){ if (!paused) tryPlay(); });
  v.addEventListener('loadeddata', function(){ if (!paused) tryPlay(); });
  window.__livewallSetPaused = function(p){
    paused = !!p;
    try { if (paused) v.pause(); else tryPlay(); } catch (e) {}
    return paused;
  };
  window.__livewallSetMuted = function(m){ try { v.muted = !!m; } catch (e) {} return v.muted; };
  window.__livewallDebug = function(){
    return { type: 'video', paused: paused, pausedMedia: !!v.paused, readyState: v.readyState,
      videoTime: v.currentTime || 0, duration: v.duration || 0, width: v.videoWidth || 0,
      height: v.videoHeight || 0, frames: (v.getVideoPlaybackQuality ? v.getVideoPlaybackQuality().totalVideoFrames : 0) || 0,
      errors: errors.slice() };
  };
  function retryCheck(){
    if (!paused && v.readyState < 2 && retries < 3) {
      retries++;
      try { v.load(); tryPlay(); } catch (e) {}
      setTimeout(retryCheck, 2200);
    }
  }
  setTimeout(retryCheck, 2200);
  tryPlay();
})();
</script></body></html>)HTML";

const char* kImageTemplate = R"HTML(<!doctype html><html><head><meta charset="utf-8"><title>__TITLE__</title><style>
html,body{margin:0;padding:0;width:100%;height:100%;overflow:hidden;background:#000;}
img{display:block;position:fixed;left:0;top:0;width:100vw;height:100vh;object-fit:cover;-webkit-user-drag:none;}
</style></head><body>
<img id="i" src="__URL__" alt="">
<script>
(function(){
  var img = document.getElementById('i');
  var errors = [];
  var paused = false;
  window.__livewallErrors = errors;
  img.addEventListener('error', function(){ errors.push('image error'); });
  window.__livewallSetPaused = function(p){ paused = !!p; return paused; };
  window.__livewallDebug = function(){
    return { type: 'image', paused: paused, complete: !!img.complete, width: img.naturalWidth || 0,
      height: img.naturalHeight || 0, frames: img.complete && img.naturalWidth > 0 ? 1 : 0, errors: errors.slice() };
  };
})();
</script></body></html>)HTML";

const char* kBootstrapTemplate = R"JS((function(){
  var settings = __SETTINGS__;
  window.LIVEWALL_SETTINGS = settings;
  window.__livewallErrors = window.__livewallErrors || [];
  window.addEventListener('error', function(e){
    try { window.__livewallErrors.push(String((e && (e.message || e.error)) || 'script error')); } catch (err) {}
  });
  window.livewall = window.livewall || {};
  window.livewall.settings = settings;
  window.livewall.paused = false;
  window.livewall.on = function(name, fn){
    if (typeof fn !== 'function') return;
    window.addEventListener('livewall:' + name, fn);
  };
  if (typeof window.__livewallSetPaused !== 'function') {
    window.__livewallSetPaused = function(p){
      window.livewall.paused = !!p;
      try { window.dispatchEvent(new CustomEvent(p ? 'livewall:pause' : 'livewall:resume', { detail: { paused: !!p } })); } catch (e) {}
      return !!p;
    };
  }
  if (typeof window.__livewallDebug !== 'function') {
    window.__livewallDebug = function(){
      return { type: 'web', paused: !!window.livewall.paused, frames: window.__livewallFrames || 0,
        errors: (window.__livewallErrors || []).slice() };
    };
  }
})();)JS";

} // namespace

const std::string& runtime_js() {
    static const std::string js(kRuntimeJs);
    return js;
}

std::string scene_html(const std::string& scene_json, const std::string& settings_json, const std::string& title) {
    // Validate/normalize first, then embed script-safe JSON.
    JsonNode* normalized = scene::validate_scene_json(scene_json);
    JDoc ndoc(normalized);
    std::string scene_safe = json_for_script(ndoc.dump(false));
    std::string settings_safe = json_for_script(settings_json.empty() ? "{}" : settings_json);
    std::string doc;
    doc.reserve(2000 + runtime_js().size() + scene_safe.size());
    doc += "<!doctype html><html><head><meta charset=\"utf-8\"><title>";
    doc += html_escape(title);
    doc += "</title><style>";
    doc += kBaseStyle;
    doc += "#livewall-canvas{display:block;position:fixed;left:0;top:0;width:100vw;height:100vh;}</style></head><body>"
           "<canvas id=\"livewall-canvas\"></canvas>"
           "<script>window.__livewallErrors=[];window.addEventListener('error',function(e){try{var m=String((e&&(e.message||e.error))||'script error');if(e&&e.lineno)m+=' @'+(e.filename||'')+':'+e.lineno+':'+(e.colno||0);window.__livewallErrors.push(m);}catch(x){}});"
           "window.__LIVEWALL_SCENE__=";
    doc += scene_safe;
    doc += ";window.__LIVEWALL_SETTINGS__=";
    doc += settings_safe;
    doc += ";</script><script>";
    doc += runtime_js();
    doc += "</script></body></html>";
    return doc;
}

std::string video_html(const std::string& url, bool muted, const std::string& title) {
    std::string doc = kVideoTemplate;
    doc = replace_all(doc, "__TITLE__", html_escape(title));
    doc = replace_all(doc, "__URL__", html_escape(url));
    if (!muted) doc = replace_all(doc, "autoplay loop muted playsinline", "autoplay loop playsinline");
    return doc;
}

std::string image_html(const std::string& url, const std::string& title) {
    std::string doc = kImageTemplate;
    doc = replace_all(doc, "__TITLE__", html_escape(title));
    doc = replace_all(doc, "__URL__", html_escape(url));
    return doc;
}

std::string bootstrap_js(const std::string& settings_json) {
    return replace_all(kBootstrapTemplate, "__SETTINGS__", json_for_script(settings_json.empty() ? "{}" : settings_json));
}

RenderSpec build_spec(const Wallpaper& wall, const std::map<std::string, SettingValue>& stored_settings, int fps,
                      bool mute_video) {
    RenderSpec spec;
    spec.title = wall.project.title;
    JDoc settings_doc(wall.render_settings_json(stored_settings, fps));
    std::string settings_json = settings_doc.dump(false);
    std::string base = root_uri(wall);
    const std::string& type = wall.project.type;
    if (type == "web") {
        spec.kind = "web";
        spec.mode = "uri";
        spec.uri = entry_uri(wall);
        spec.base_uri = base;
        spec.native_pause = false;
        spec.bootstrap_js = bootstrap_js(settings_json);
        return spec;
    }
    if (type == "video") {
        spec.kind = "video";
        spec.mode = "html";
        spec.html = video_html(entry_uri(wall), mute_video, spec.title);
        spec.base_uri = base;
        spec.native_pause = true;
        return spec;
    }
    if (type == "image") {
        spec.kind = "image";
        spec.mode = "html";
        spec.html = image_html(entry_uri(wall), spec.title);
        spec.base_uri = base;
        spec.native_pause = true;
        return spec;
    }
    if (type == "scene") {
        std::string text;
        if (!read_file(wall.entry_path(), text, 8 * 1024 * 1024)) throw Error("invalid scene for " + wall.id + ": cannot read file");
        spec.kind = "scene";
        spec.mode = "html";
        spec.base_uri = base;
        spec.native_pause = true;
        spec.html = scene_html(text, settings_json, spec.title);
        return spec;
    }
    throw Error("unsupported wallpaper type: " + type);
}

RenderSpec scene_spec(const std::string& scene_json, JsonObject* settings_obj, const std::string& base_uri, int fps,
                      const std::string& title, bool validate) {
    RenderSpec spec;
    spec.kind = "scene";
    spec.mode = "html";
    spec.base_uri = base_uri;
    spec.native_pause = true;
    spec.title = title;
    JDoc settings = JDoc::object();
    if (settings_obj) {
        GList* members = json_object_get_members(settings_obj);
        for (GList* l = members; l; l = l->next) {
            const char* k = static_cast<const char*>(l->data);
            json_object_set_member(settings.obj(), k, json_node_copy(json_object_get_member(settings_obj, k)));
        }
        g_list_free(members);
    }
    j_set_int(settings.obj(), "__fps", fps);
    std::string settings_json = settings.dump(false);
    if (validate) {
        spec.html = scene_html(scene_json, settings_json, title);
    } else {
        // Fast editor path: embed as-is (runtime.js tolerates partially edited scenes).
        std::string doc;
        doc += "<!doctype html><html><head><meta charset=\"utf-8\"><title>";
        doc += html_escape(title);
        doc += "</title><style>";
        doc += kBaseStyle;
        doc += "#livewall-canvas{display:block;position:fixed;left:0;top:0;width:100vw;height:100vh;}</style></head><body>"
               "<canvas id=\"livewall-canvas\"></canvas><script>window.__livewallErrors=[];"
               "window.addEventListener('error',function(e){try{var m=String((e&&(e.message||e.error))||'script error');if(e&&e.lineno)m+=' @'+(e.filename||'')+':'+e.lineno+':'+(e.colno||0);window.__livewallErrors.push(m);}catch(x){}});"
               "window.__LIVEWALL_SCENE__=";
        doc += json_for_script(scene_json.empty() ? "{}" : scene_json);
        doc += ";window.__LIVEWALL_SETTINGS__=";
        doc += json_for_script(settings_json);
        doc += ";</script><script>";
        doc += runtime_js();
        doc += "</script></body></html>";
        spec.html = doc;
    }
    return spec;
}

} // namespace lw::render
