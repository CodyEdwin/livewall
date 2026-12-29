#include "daemon.h"

#include "core/ipc.h"
#include "core/json_util.h"
#include "core/paths.h"

#include <glib-unix.h>
#include <sys/stat.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <iostream>

namespace lw::engine {

struct Daemon::Client {
    Daemon* self = nullptr;
    GSocketConnection* conn = nullptr;
    GDataInputStream* in = nullptr;
    bool subscribed = false;
    bool alive = true;
};

Daemon::Daemon(const fs::path& layout_file) : engine_(layout_file) {}

Daemon::~Daemon() {
    cleanup();
}

bool Daemon::setup_socket(std::string& error) {
    fs::path sp = paths::socket_path();
    std::error_code ec;
    if (!sp.parent_path().empty()) fs::create_directories(sp.parent_path(), ec);
    if (fs::exists(sp, ec)) {
        if (ipc::ping(sp, nullptr, 500)) {
            error = "engine already running (socket " + sp.string() + ")";
            return false;
        }
        fs::remove(sp, ec);
    }
    listener_ = g_socket_listener_new();
    GSocketAddress* addr = g_unix_socket_address_new(sp.c_str());
    GError* err = nullptr;
    gboolean ok = g_socket_listener_add_address(listener_, addr, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_DEFAULT,
                                                nullptr, nullptr, &err);
    g_object_unref(addr);
    if (!ok) {
        error = std::string("cannot bind socket ") + sp.string() + ": " + (err ? err->message : "unknown");
        if (err) g_error_free(err);
        return false;
    }
    ::chmod(sp.c_str(), 0600);
    return true;
}

void Daemon::cleanup() {
    if (listener_) {
        g_socket_listener_close(listener_);
        g_object_unref(listener_);
        listener_ = nullptr;
    }
    std::vector<Client*> copy(subscribers_.begin(), subscribers_.end());
    for (Client* c : copy) destroy_client(c);
    subscribers_.clear();
    if (engine_.started()) engine_.shutdown();
    std::error_code ec;
    fs::remove(paths::socket_path(), ec);
}

int Daemon::run() {
    ::signal(SIGPIPE, SIG_IGN);
    std::string err;
    if (!setup_socket(err)) {
        std::fprintf(stderr, "livewall daemon: %s\n", err.c_str());
        return 1;
    }
    int gtk_argc = 0;
    char** gtk_argv = nullptr;
    gtk_init(&gtk_argc, &gtk_argv);
    loop_ = g_main_loop_new(nullptr, FALSE);
    engine_.set_state_listener([this](const std::string& state) { broadcast_state(state); });
    try {
        engine_.start();
    } catch (const std::exception& exc) {
        std::fprintf(stderr, "livewall daemon: failed to start engine: %s\n", exc.what());
        cleanup();
        g_main_loop_unref(loop_);
        loop_ = nullptr;
        return 1;
    }
    sigint_source_ = g_unix_signal_add(SIGINT, on_signal, this);
    sigterm_source_ = g_unix_signal_add(SIGTERM, on_signal, this);
    std::printf("livewall daemon listening on %s (pid %d)\n", paths::socket_path().c_str(), static_cast<int>(getpid()));
    std::fflush(stdout);
    accept_next();
    g_main_loop_run(loop_);
    g_main_loop_unref(loop_);
    loop_ = nullptr;
    if (sigint_source_) { g_source_remove(sigint_source_); sigint_source_ = 0; }
    if (sigterm_source_) { g_source_remove(sigterm_source_); sigterm_source_ = 0; }
    cleanup();
    return 0;
}

gboolean Daemon::on_signal(gpointer data) {
    auto* self = static_cast<Daemon*>(data);
    if (self) self->schedule_quit();
    return G_SOURCE_CONTINUE;
}

void Daemon::schedule_quit() {
    if (quitting_) return;
    quitting_ = true;
    g_timeout_add(20, on_quit_idle, this);
}

gboolean Daemon::on_quit_idle(gpointer data) {
    auto* self = static_cast<Daemon*>(data);
    if (self && self->loop_) g_main_loop_quit(self->loop_);
    return G_SOURCE_REMOVE;
}

void Daemon::accept_next() {
    if (!listener_ || quitting_) return;
    g_socket_listener_accept_async(listener_, nullptr, on_accept, this);
}

void Daemon::on_accept(GObject* source, GAsyncResult* res, gpointer data) {
    auto* self = static_cast<Daemon*>(data);
    GError* err = nullptr;
    GSocketConnection* conn = g_socket_listener_accept_finish(G_SOCKET_LISTENER(source), res, nullptr, &err);
    if (err) g_error_free(err);
    if (conn) {
        auto* c = new Client();
        c->self = self;
        c->conn = conn; // takes ownership of the returned ref
        c->in = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(conn)));
        g_data_input_stream_set_newline_type(c->in, G_DATA_STREAM_NEWLINE_TYPE_LF);
        g_data_input_stream_read_line_async(c->in, G_PRIORITY_DEFAULT, nullptr, on_read_line, c);
    }
    self->accept_next();
}

void Daemon::destroy_client(Client* c) {
    if (!c || !c->alive) return;
    c->alive = false;
    if (c->self) c->self->subscribers_.erase(c);
    if (c->in) {
        g_object_unref(c->in);
        c->in = nullptr;
    }
    if (c->conn) {
        g_io_stream_close(G_IO_STREAM(c->conn), nullptr, nullptr);
        g_object_unref(c->conn);
        c->conn = nullptr;
    }
    delete c;
}

void Daemon::send_line(Client* c, const std::string& line) {
    if (!c || !c->alive || !c->conn) return;
    GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(c->conn));
    std::string data = line;
    if (data.empty() || data.back() != '\n') data.push_back('\n');
    gsize written = 0;
    GError* err = nullptr;
    g_output_stream_write_all(out, data.data(), data.size(), &written, nullptr, &err);
    if (err) g_error_free(err);
}

void Daemon::broadcast(const std::string& line) {
    std::vector<Client*> copy(subscribers_.begin(), subscribers_.end());
    for (Client* c : copy) {
        if (c->alive) send_line(c, line);
    }
}

void Daemon::broadcast_state(const std::string& state_json) {
    if (state_json.empty() || state_json[0] != '{') return;
    std::string line = "{\"event\":\"state\"," + state_json.substr(1);
    broadcast(line);
}

void Daemon::on_read_line(GObject* source, GAsyncResult* res, gpointer data) {
    auto* c = static_cast<Client*>(data);
    if (!c || !c->alive) return;
    Daemon* self = c->self;
    GError* err = nullptr;
    gsize length = 0;
    char* line = g_data_input_stream_read_line_finish(c->in, res, &length, &err);
    if (err) g_error_free(err);
    if (!line) {
        self->destroy_client(c);
        return;
    }
    self->handle_line(c, line);
    g_free(line);
    if (!c->alive) return;
    if (c->subscribed) {
        g_data_input_stream_read_line_async(c->in, G_PRIORITY_DEFAULT, nullptr, on_read_line, c);
    } else {
        self->destroy_client(c);
    }
}

void Daemon::handle_line(Client* c, char* line) {
    std::string reply;
    bool want_quit = false;
    try {
        JDoc req = JDoc::parse(line, "request");
        if (!req.is_object()) throw Error("request must be a JSON object");
        JsonObject* ro = req.obj();
        std::string cmd = jstr(ro, "cmd");
        if (cmd == "subscribe") {
            if (!c->subscribed) {
                c->subscribed = true;
                subscribers_.insert(c);
            }
            std::string state = engine_.status_json().dump(false);
            send_line(c, "{\"event\":\"state\"," + state.substr(1));
            return;
        }
        JDoc out = engine_.handle_command(ro);
        reply = out.dump(false);
        if (cmd == "quit") want_quit = true;
    } catch (const std::exception& exc) {
        JDoc e = JDoc::object();
        j_set_bool(e.obj(), "ok", false);
        j_set_string(e.obj(), "error", exc.what());
        reply = e.dump(false);
    }
    send_line(c, reply);
    if (want_quit) schedule_quit();
}

} // namespace lw::engine
