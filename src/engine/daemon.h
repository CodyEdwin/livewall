// Daemon: hosts the Engine and serves JSON-lines IPC on a Unix socket using GIO.
#pragma once

#include "engine.h"

#include <gio/gio.h>
#include <glib.h>

#include <set>
#include <string>

namespace lw::engine {

class Daemon {
public:
    explicit Daemon(const fs::path& layout_file = {});
    ~Daemon();
    int run();

private:
    struct Client;

    Engine engine_;
    GSocketListener* listener_ = nullptr;
    GMainLoop* loop_ = nullptr;
    std::set<Client*> subscribers_;
    guint sigint_source_ = 0;
    guint sigterm_source_ = 0;
    bool quitting_ = false;

    bool setup_socket(std::string& error);
    void cleanup();
    void accept_next();
    static void on_accept(GObject* source, GAsyncResult* res, gpointer data);
    static void on_read_line(GObject* source, GAsyncResult* res, gpointer data);
    void handle_line(Client* client, char* line);
    void broadcast_state(const std::string& state_json);
    void broadcast(const std::string& line);
    void send_line(Client* client, const std::string& line);
    void destroy_client(Client* client);
    void schedule_quit();
    static gboolean on_quit_idle(gpointer data);
    static gboolean on_signal(gpointer data);
};

} // namespace lw::engine
