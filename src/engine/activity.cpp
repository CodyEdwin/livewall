#include "activity.h"

#define WNCK_I_KNOW_THIS_IS_UNSTABLE 1
#include <libwnck/libwnck.h>
#include <X11/Xlib.h>
#include <X11/extensions/scrnsaver.h>

#include <cstdlib>
#include <cstring>

namespace lw::engine {

struct ActivityMonitor::Impl {
    Display* dpy = nullptr;
    XScreenSaverInfo* ss_info = nullptr;
};

ActivityMonitor::ActivityMonitor() : impl_(new Impl()) {
    impl_->dpy = XOpenDisplay(nullptr);
    if (impl_->dpy) impl_->ss_info = XScreenSaverAllocInfo();
}

ActivityMonitor::~ActivityMonitor() {
    if (!impl_) return;
    if (impl_->ss_info) XFree(impl_->ss_info);
    if (impl_->dpy) XCloseDisplay(impl_->dpy);
    delete impl_;
}

ActiveWindow ActivityMonitor::active_window(pid_t own_pid, const std::vector<Monitor>& monitors) const {
    ActiveWindow out;
    WnckScreen* screen = wnck_screen_get_default();
    if (!screen) return out;
    wnck_screen_force_update(screen);
    WnckWindow* win = wnck_screen_get_active_window(screen);
    if (!win) return out;
    WnckWindowType wt = wnck_window_get_window_type(win);
    if (wt == WNCK_WINDOW_DESKTOP) {
        out.is_desktop = true;
        return out;
    }
    out.valid = true;
    out.pid = static_cast<pid_t>(wnck_window_get_pid(win));
    const char* name = wnck_window_get_name(win);
    out.name = name ? name : "";
    const char* cls = wnck_window_get_class_group_name(win);
    out.wm_class = cls ? cls : "";
    switch (wt) {
        case WNCK_WINDOW_NORMAL: out.type = "normal"; break;
        case WNCK_WINDOW_DIALOG: out.type = "dialog"; break;
        case WNCK_WINDOW_DOCK: out.type = "dock"; break;
        case WNCK_WINDOW_TOOLBAR: out.type = "toolbar"; break;
        case WNCK_WINDOW_MENU: out.type = "menu"; break;
        case WNCK_WINDOW_UTILITY: out.type = "utility"; break;
        case WNCK_WINDOW_SPLASHSCREEN: out.type = "splash"; break;
        default: out.type = "other"; break;
    }
    out.is_desktop = (wt == WNCK_WINDOW_DOCK || wt == WNCK_WINDOW_DESKTOP || wt == WNCK_WINDOW_TOOLBAR ||
                      wt == WNCK_WINDOW_MENU || wt == WNCK_WINDOW_SPLASHSCREEN);
    out.is_own = own_pid > 0 && out.pid == own_pid;
    wnck_window_get_geometry(win, &out.x, &out.y, &out.width, &out.height);
    out.fullscreen = wnck_window_is_fullscreen(win) ? true : false;
    if (!out.fullscreen && !out.is_own) {
        for (const auto& m : monitors) {
            if (out.x <= m.x + 4 && out.y <= m.y + 4 && out.width >= m.width - 8 && out.height >= m.height - 8) {
                out.fullscreen = true;
                break;
            }
        }
    }
    return out;
}

long long ActivityMonitor::idle_ms() const {
    if (!impl_ || !impl_->dpy || !impl_->ss_info) return -1;
    if (!XScreenSaverQueryInfo(impl_->dpy, DefaultRootWindow(impl_->dpy), impl_->ss_info)) return -1;
    return static_cast<long long>(impl_->ss_info->idle);
}

} // namespace lw::engine
