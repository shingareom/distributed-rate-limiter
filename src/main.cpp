#include "rate_limiter/policy_manager.hpp"
#include "http/http_server.hpp"

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <atomic>

// ── Global signal handling ─────────────────────────────────────────────────────

static std::atomic<bool> g_shutdown{false};

static void signal_handler(int sig) {
    std::cout << "\n[RateLimiter] Received signal " << sig << " — shutting down...\n";
    g_shutdown.store(true);
}

// ── Argument parsing ───────────────────────────────────────────────────────────

struct ServerArgs {
    int  port        = 8080;
    int  workers     = 8;
    bool show_help   = false;
};

static ServerArgs parse_args(int argc, char* argv[]) {
    ServerArgs args;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            args.show_help = true;
            return args;
        }
        if (arg == "--port" && i + 1 < argc) {
            args.port = std::stoi(argv[++i]);
        } else if (arg == "--workers" && i + 1 < argc) {
            args.workers = std::stoi(argv[++i]);
        }
    }
    return args;
}

static void print_help(const char* prog) {
    std::cout << "Distributed API Rate Limiter & Traffic Scheduler\n\n"
              << "Usage: " << prog << " [options]\n\n"
              << "Options:\n"
              << "  --port <N>      Port to listen on (default: 8080)\n"
              << "  --workers <N>   Number of worker threads (default: 8)\n"
              << "  --help          Show this help message\n\n"
              << "REST API Endpoints:\n"
              << "  POST   /policy               Create or update a client rate-limit policy\n"
              << "  GET    /policy/{client_id}   Retrieve a client's policy\n"
              << "  DELETE /policy/{client_id}   Remove a client's policy\n"
              << "  GET    /policies             List all registered clients\n"
              << "  POST   /check/{client_id}    Check if a request is allowed\n"
              << "  GET    /stats/{client_id}    Get per-client statistics\n"
              << "  GET    /stats                Get global statistics\n"
              << "  POST   /benchmark            Run traffic simulation benchmark\n"
              << "  GET    /health               Health check\n\n"
              << "Example — Create a token bucket policy:\n"
              << "  curl -s -X POST http://localhost:8080/policy \\\n"
              << "       -H 'Content-Type: application/json' \\\n"
              << "       -d '{\"client_id\":\"user1\",\"algorithm\":\"token_bucket\",\n"
              << "            \"max_tokens\":10,\"refill_rate\":2}'\n\n"
              << "Example — Check rate limit:\n"
              << "  curl -s -X POST http://localhost:8080/check/user1\n\n"
              << "Example — Run benchmark (10 clients × 100 requests):\n"
              << "  curl -s -X POST http://localhost:8080/benchmark \\\n"
              << "       -d '{\"clients\":10,\"requests_per_client\":100}'\n";
}

// ── Entry point ────────────────────────────────────────────────────────────────

int main(int argc, char* argv[]) {
    ServerArgs args = parse_args(argc, argv);

    if (args.show_help) {
        print_help(argv[0]);
        return 0;
    }

    // Register signal handlers for graceful shutdown
    std::signal(SIGINT,  signal_handler);
    std::signal(SIGTERM, signal_handler);

    // Core rate-limiting policy registry
    ratelimiter::PolicyManager policy_manager;

    // Pre-register a demo client
    {
        ratelimiter::ClientPolicy demo;
        demo.client_id   = "demo_client";
        demo.algorithm   = ratelimiter::Algorithm::TOKEN_BUCKET;
        demo.max_tokens  = 10.0;
        demo.refill_rate = 2.0;
        demo.description = "Demo — 10 burst, refills 2/sec";
        policy_manager.upsert_policy(demo);

        ratelimiter::ClientPolicy demo2;
        demo2.client_id    = "demo_sliding";
        demo2.algorithm    = ratelimiter::Algorithm::SLIDING_WINDOW;
        demo2.max_requests = 5;
        demo2.window_ms    = 1000;
        demo2.description  = "Demo — 5 req per second (sliding window)";
        policy_manager.upsert_policy(demo2);
    }

    // Configure and start HTTP server
    http::HttpServer::Config srv_cfg;
    srv_cfg.port             = args.port;
    srv_cfg.num_workers      = args.workers;
    srv_cfg.backlog          = 128;
    srv_cfg.recv_timeout_ms  = 5000;

    http::HttpServer server(policy_manager, srv_cfg);

    try {
        server.start();
    } catch (const std::exception& e) {
        std::cerr << "[RateLimiter] Fatal error: " << e.what() << "\n";
        return 1;
    }

    std::cout << "[RateLimiter] Goodbye.\n";
    return 0;
}
