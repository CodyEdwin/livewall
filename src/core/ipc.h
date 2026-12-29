// JSON-lines IPC over a Unix domain socket (client side helpers).
#pragma once

#include "util.h"

#include <string>

namespace lw::ipc {

// Send one JSON request line and read one JSON reply line. Returns false on
// connection/timeout/protocol errors and fills `error`.
bool request(const fs::path& socket_path, const std::string& request_json, std::string& reply_json,
             std::string& error, int timeout_ms = 8000);

// Quick ping used for engine discovery / readiness checks.
bool ping(const fs::path& socket_path, std::string* reply = nullptr, int timeout_ms = 800);

// Build a request object from a command and optional extra raw JSON fields.
std::string make_request(const std::string& cmd, const std::string& extra_fields = "");

} // namespace lw::ipc
