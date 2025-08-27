#pragma once

#include "rate_limiter/policy_manager.hpp"
#include "scheduler/traffic_scheduler.hpp"
#include <functional>
#include <string>
#include <atomic>

namespace http {

struct HttpRequest;
class  HttpResponse;

/**
 * Lightweight HTTP/1.1 Server
 *
 * Uses POSIX BSD sockets directly (no dependencies).
 * Accept loop runs in main thread; each connection is handed off
 * to a TrafficScheduler for concurrent processing.
 *
 * Routes:
 *   POST   /policy               - Create/update client policy
 *   GET    /policy/{client_id}   - Get policy
 *   DELETE /policy/{client_id}   - Delete policy
 *   GET    /policies             - List all policies
 *   POST   /check/{client_id}    - Check rate limit
 *   GET    /stats/{client_id}    - Client statistics
 *   GET    /stats                - Global statistics
 *   POST   /benchmark            - Run traffic simulation
 *   GET    /health               - Health check
 */
class HttpServer {
public:
    struct Config {
        int         port          = 8080;
        int         backlog       = 128;
        int         num_workers   = 8;
        int         recv_timeout_ms = 5000;
    };

    explicit HttpServer(ratelimiter::PolicyManager& policy_manager,
                        const Config& config);
    ~HttpServer();

    /// Bind, listen and enter accept loop (blocking)
    void start();

    /// Signal the server to stop (can be called from signal handler)
    void stop();

    bool is_running() const { return running_.load(); }
    int  port()       const { return config_.port; }

private:
    void handle_connection(int client_fd);
    HttpResponse route(const HttpRequest& req);

    // Route handlers
    HttpResponse handle_create_policy(const HttpRequest& req);
    HttpResponse handle_get_policy(const HttpRequest& req, const std::string& client_id);
    HttpResponse handle_delete_policy(const HttpRequest& req, const std::string& client_id);
    HttpResponse handle_list_policies(const HttpRequest& req);
    HttpResponse handle_check(const HttpRequest& req, const std::string& client_id);
    HttpResponse handle_client_stats(const HttpRequest& req, const std::string& client_id);
    HttpResponse handle_global_stats(const HttpRequest& req);
    HttpResponse handle_benchmark(const HttpRequest& req);
    HttpResponse handle_health(const HttpRequest& req);

    ratelimiter::PolicyManager&        policy_manager_;
    Config                             config_;
    int                                server_fd_{-1};
    std::atomic<bool>                  running_{false};
    std::unique_ptr<scheduler::TrafficScheduler> scheduler_;
};

} // namespace http
