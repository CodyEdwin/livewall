// X11 activity detection: active fullscreen/application window and idle time.
#pragma once

#include "monitors.h"

#include <sys/types.h>

#include <string>
#include <vector>

namespace lw::engine {

struct ActiveWindow {
    bool valid = false;
    pid_t pid = 0;
    std::string name;
    std::string wm_class;
    std::string type;
    bool fullscreen = false;   // _NET_WM_STATE_FULLSCREEN or covers a whole monitor
    bool is_own = false;       // belongs to this LiveWall process
    bool is_desktop = false;   // desktop/dock/panel windows are ignored
    int x = 0, y = 0, width = 0, height = 0;
};

class ActivityMonitor {
public:
    ActivityMonitor();
    ~ActivityMonitor();
    ActivityMonitor(const ActivityMonitor&) = delete;
    ActivityMonitor& operator=(const ActivityMonitor&) = delete;

    // Inspects the currently active X11 window. Returns valid=false when there is none.
    ActiveWindow active_window(pid_t own_pid, const std::vector<Monitor>& monitors) const;
    // Milliseconds since the last user input (XScreenSaver extension); -1 if unavailable.
    long long idle_ms() const;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

} // namespace lw::engine
