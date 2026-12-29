#include "ipc.h"

#include <cerrno>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace lw::ipc {

bool request(const fs::path& socket_path, const std::string& request_json, std::string& reply_json,
             std::string& error, int timeout_ms) {
    reply_json.clear();
    error.clear();
    std::string path = socket_path.string();
    if (path.size() >= sizeof(sockaddr_un::sun_path)) {
        error = "socket path too long";
        return false;
    }
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        error = std::string("socket: ") + std::strerror(errno);
        return false;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        error = std::string("connect: ") + std::strerror(errno);
        ::close(fd);
        return false;
    }
    std::string line = request_json;
    if (line.empty() || line.back() != '\n') line.push_back('\n');
    std::size_t off = 0;
    while (off < line.size()) {
        pollfd pfd{fd, POLLOUT, 0};
        int pr = ::poll(&pfd, 1, timeout_ms);
        if (pr <= 0) {
            error = pr == 0 ? "timeout sending request" : std::string("poll: ") + std::strerror(errno);
            ::close(fd);
            return false;
        }
        ssize_t n = ::send(fd, line.data() + off, line.size() - off, MSG_NOSIGNAL);
        if (n <= 0) {
            error = std::string("send: ") + std::strerror(errno);
            ::close(fd);
            return false;
        }
        off += static_cast<std::size_t>(n);
    }
    while (true) {
        pollfd pfd{fd, POLLIN, 0};
        int pr = ::poll(&pfd, 1, timeout_ms);
        if (pr <= 0) {
            error = pr == 0 ? "timeout waiting for engine reply" : std::string("poll: ") + std::strerror(errno);
            ::close(fd);
            return false;
        }
        char buf[4096];
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            error = std::string("recv: ") + std::strerror(errno);
            ::close(fd);
            return false;
        }
        if (n == 0) {
            ::close(fd);
            if (reply_json.empty()) {
                error = "engine closed the connection";
                return false;
            }
            return true;
        }
        reply_json.append(buf, static_cast<std::size_t>(n));
        if (reply_json.find('\n') != std::string::npos) {
            reply_json = reply_json.substr(0, reply_json.find('\n'));
            ::close(fd);
            return true;
        }
        if (reply_json.size() > 8 * 1024 * 1024) {
            error = "reply too large";
            ::close(fd);
            return false;
        }
    }
}

bool ping(const fs::path& socket_path, std::string* reply, int timeout_ms) {
    std::string out, err;
    if (!request(socket_path, "{\"cmd\":\"ping\"}", out, err, timeout_ms)) return false;
    if (reply) *reply = out;
    return out.find("\"ok\":true") != std::string::npos || out.find("\"ok\": true") != std::string::npos;
}

std::string make_request(const std::string& cmd, const std::string& extra_fields) {
    std::string out = "{\"cmd\":" + json_string_escape(cmd);
    if (!extra_fields.empty()) {
        out += ",";
        out += extra_fields;
    }
    out += "}";
    return out;
}

} // namespace lw::ipc
