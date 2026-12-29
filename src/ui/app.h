// GTK3 wallpaper browser / editor UI.
#pragma once

namespace lw::ui {

// Opens the main window and runs the GTK main loop until it closes.
// Env hooks used by tests: LIVEWALL_UI_TAB, LIVEWALL_UI_AUTOCLOSE_MS, LIVEWALL_UI_SHOT,
// LIVEWALL_UI_EXPORT_SPEC ("id=dest"), LIVEWALL_UI_IMPORT_PATH (same path as drag & drop).
int run_ui();

} // namespace lw::ui
