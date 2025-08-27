#include "http/http_server.hpp"
#include "http/http_request.hpp"
#include "http/http_response.hpp"
#include "benchmark/benchmark.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace http {

// ── Construction ───────────────────────────────────────────────────────────────

HttpServer::HttpServer(ratelimiter::PolicyManager& pm, const Config& config)
    : policy_manager_(pm)
    , config_(config)
    , scheduler_(std::make_unique<scheduler::TrafficScheduler>(
          scheduler::TrafficScheduler::Config{
              static_cast<size_t>(config.num_workers), 4096
          }))
{}

HttpServer::~HttpServer() {
    stop();
}

// ── Start / Stop ───────────────────────────────────────────────────────────────

void HttpServer::start() {
    server_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd_ < 0)
        throw std::runtime_error("Failed to create socket");

    int opt = 1;
    ::setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    ::setsockopt(server_fd_, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(static_cast<uint16_t>(config_.port));

    if (::bind(server_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
        throw std::runtime_error("Bind failed on port " + std::to_string(config_.port));

    if (::listen(server_fd_, config_.backlog) < 0)
        throw std::runtime_error("Listen failed");

    running_.store(true);
    std::cout << "[RateLimiter] Server listening on port " << config_.port
              << " with " << config_.num_workers << " workers\n";
    std::cout << "[RateLimiter] Endpoints:\n"
              << "  POST   /policy\n"
              << "  GET    /policy/{client_id}\n"
              << "  DELETE /policy/{client_id}\n"
              << "  GET    /policies\n"
              << "  POST   /check/{client_id}\n"
              << "  GET    /stats/{client_id}\n"
              << "  GET    /stats\n"
              << "  POST   /benchmark\n"
              << "  GET    /health\n";

    while (running_.load()) {
        sockaddr_in client_addr{};
        socklen_t   client_len = sizeof(client_addr);
        int client_fd = ::accept(server_fd_,
                                  reinterpret_cast<sockaddr*>(&client_addr),
                                  &client_len);
        if (client_fd < 0) {
            if (!running_.load()) break;
            continue;
        }

        // Submit connection to scheduler (thread pool)
        bool submitted = scheduler_->submit([this, client_fd]() {
            handle_connection(client_fd);
        });

        if (!submitted) {
            // Back-pressure: queue full — respond with 429 immediately
            std::string resp = HttpResponse::too_many_requests(0).to_string();
            ::send(client_fd, resp.c_str(), resp.size(), 0);
            ::close(client_fd);
        }
    }
}

void HttpServer::stop() {
    running_.store(false);
    if (server_fd_ >= 0) {
        ::shutdown(server_fd_, SHUT_RDWR);
        ::close(server_fd_);
        server_fd_ = -1;
    }
    scheduler_->shutdown();
}

// ── Connection Handling ────────────────────────────────────────────────────────

void HttpServer::handle_connection(int client_fd) {
    // Set receive timeout
    struct timeval tv{};
    tv.tv_sec  = config_.recv_timeout_ms / 1000;
    tv.tv_usec = (config_.recv_timeout_ms % 1000) * 1000;
    ::setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    char buffer[8192] = {};
    ssize_t bytes     = ::recv(client_fd, buffer, sizeof(buffer) - 1, 0);

    std::string response_str;
    if (bytes <= 0) {
        response_str = HttpResponse::bad_request("Empty or timeout").to_string();
    } else {
        std::string raw(buffer, static_cast<size_t>(bytes));
        HttpRequest req = parse_request(raw);

        HttpResponse resp = req.is_valid()
            ? route(req)
            : HttpResponse::bad_request("Invalid HTTP request");

        response_str = resp.to_string();
    }

    ::send(client_fd, response_str.c_str(), response_str.size(), 0);
    ::close(client_fd);
}

// ── Router ─────────────────────────────────────────────────────────────────────

HttpResponse HttpServer::route(const HttpRequest& req) {
    auto segs = req.path_segments();

    try {
        // GET /health
        if (req.method == "GET" && req.path == "/health")
            return handle_health(req);

        // GET /stats  (global)
        if (req.method == "GET" && req.path == "/stats")
            return handle_global_stats(req);

        // GET /policies
        if (req.method == "GET" && req.path == "/policies")
            return handle_list_policies(req);

        // POST /policy
        if (req.method == "POST" && req.path == "/policy")
            return handle_create_policy(req);

        // POST /benchmark
        if (req.method == "POST" && req.path == "/benchmark")
            return handle_benchmark(req);

        if (segs.size() == 2) {
            const std::string& resource = segs[0];
            const std::string& id       = segs[1];

            if (resource == "policy") {
                if (req.method == "GET")    return handle_get_policy(req, id);
                if (req.method == "DELETE") return handle_delete_policy(req, id);
                if (req.method == "PUT" ||
                    req.method == "PATCH")  return handle_create_policy(req);
            }
            if (resource == "check")
                return handle_check(req, id);
            if (resource == "stats")
                return handle_client_stats(req, id);
        }

        return HttpResponse::not_found("Route not found: " + req.method + " " + req.path);

    } catch (const std::exception& e) {
        return HttpResponse::internal_error(e.what());
    }
}

// ── Route Handlers ─────────────────────────────────────────────────────────────

static std::string extract_json_string(const std::string& json, const std::string& key) {
    auto kpos = json.find("\"" + key + "\"");
    if (kpos == std::string::npos) return "";
    auto colon = json.find(':', kpos);
    if (colon == std::string::npos) return "";
    auto vstart = json.find('"', colon);
    if (vstart == std::string::npos) return "";
    auto vend = json.find('"', vstart + 1);
    if (vend == std::string::npos) return "";
    return json.substr(vstart + 1, vend - vstart - 1);
}

static double extract_json_number(const std::string& json, const std::string& key, double def) {
    auto kpos = json.find("\"" + key + "\"");
    if (kpos == std::string::npos) return def;
    auto colon = json.find(':', kpos);
    if (colon == std::string::npos) return def;
    try { return std::stod(json.substr(colon + 1)); }
    catch (...) { return def; }
}

HttpResponse HttpServer::handle_create_policy(const HttpRequest& req) {
    const std::string& body = req.body;
    if (body.empty())
        return HttpResponse::bad_request("Request body is empty");

    ratelimiter::ClientPolicy policy;
    policy.client_id   = extract_json_string(body, "client_id");
    std::string algo   = extract_json_string(body, "algorithm");
    policy.description = extract_json_string(body, "description");

    if (policy.client_id.empty())
        return HttpResponse::bad_request("Missing required field: client_id");

    policy.algorithm  = (algo == "sliding_window")
        ? ratelimiter::Algorithm::SLIDING_WINDOW
        : ratelimiter::Algorithm::TOKEN_BUCKET;

    policy.max_tokens   = extract_json_number(body, "max_tokens",   100.0);
    policy.refill_rate  = extract_json_number(body, "refill_rate",   10.0);
    policy.max_requests = static_cast<uint32_t>(extract_json_number(body, "max_requests", 100.0));
    policy.window_ms    = static_cast<uint32_t>(extract_json_number(body, "window_ms",   1000.0));
    policy.enabled      = true;

    bool is_new = policy_manager_.upsert_policy(policy);

    std::ostringstream oss;
    oss << "{"
        << "\"status\":\"" << (is_new ? "created" : "updated") << "\","
        << "\"client_id\":\"" << policy.client_id << "\","
        << "\"algorithm\":\"" << (algo.empty() ? "token_bucket" : algo) << "\","
        << "\"max_tokens\":"   << policy.max_tokens << ","
        << "\"refill_rate\":"  << policy.refill_rate << ","
        << "\"max_requests\":" << policy.max_requests << ","
        << "\"window_ms\":"    << policy.window_ms
        << "}";

    return is_new ? HttpResponse::created(oss.str()) : HttpResponse::ok(oss.str());
}

HttpResponse HttpServer::handle_get_policy(const HttpRequest& req, const std::string& client_id) {
    (void)req;
    auto opt = policy_manager_.get_policy(client_id);
    if (!opt) return HttpResponse::not_found("Client not found: " + client_id);

    const auto& p = *opt;
    std::string algo_str = (p.algorithm == ratelimiter::Algorithm::TOKEN_BUCKET)
        ? "token_bucket" : "sliding_window";

    std::ostringstream oss;
    oss << "{"
        << "\"client_id\":\""  << p.client_id   << "\","
        << "\"algorithm\":\""  << algo_str       << "\","
        << "\"max_tokens\":"   << p.max_tokens   << ","
        << "\"refill_rate\":"  << p.refill_rate  << ","
        << "\"max_requests\":" << p.max_requests << ","
        << "\"window_ms\":"    << p.window_ms    << ","
        << "\"enabled\":"      << (p.enabled ? "true" : "false") << ","
        << "\"description\":\"" << p.description << "\""
        << "}";
    return HttpResponse::ok(oss.str());
}

HttpResponse HttpServer::handle_delete_policy(const HttpRequest& req, const std::string& client_id) {
    (void)req;
    if (!policy_manager_.remove_policy(client_id))
        return HttpResponse::not_found("Client not found: " + client_id);
    std::string body = "{\"status\":\"deleted\",\"client_id\":\"" + client_id + "\"}";
    return HttpResponse::ok(body);
}

HttpResponse HttpServer::handle_list_policies(const HttpRequest& req) {
    (void)req;
    auto clients = policy_manager_.list_clients();
    std::ostringstream oss;
    oss << "{\"clients\":[";
    for (size_t i = 0; i < clients.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "\"" << clients[i] << "\"";
    }
    oss << "],\"count\":" << clients.size() << "}";
    return HttpResponse::ok(oss.str());
}

HttpResponse HttpServer::handle_check(const HttpRequest& req, const std::string& client_id) {
    (void)req;
    auto result = policy_manager_.check_request(client_id);

    std::ostringstream oss;
    oss << "{"
        << "\"allowed\":"          << (result.allowed ? "true" : "false") << ","
        << "\"client_id\":\""      << result.client_id     << "\","
        << "\"algorithm\":\""      << result.algorithm     << "\","
        << "\"remaining\":"        << result.remaining     << ","
        << "\"retry_after_ms\":"   << result.retry_after_ms
        << "}";

    if (!result.allowed) {
        return HttpResponse::too_many_requests(result.retry_after_ms)
                   .set_json(oss.str());
    }
    return HttpResponse::ok(oss.str());
}

HttpResponse HttpServer::handle_client_stats(const HttpRequest& req, const std::string& client_id) {
    (void)req;
    // We expose global stats and check client exists
    auto opt = policy_manager_.get_policy(client_id);
    if (!opt) return HttpResponse::not_found("Client not found: " + client_id);

    // Stats are tracked in the limiter; get via global and filter
    auto gs = policy_manager_.global_stats();
    (void)gs;

    std::ostringstream oss;
    oss << "{"
        << "\"client_id\":\"" << client_id << "\","
        << "\"status\":\"Policy active\""
        << "}";
    return HttpResponse::ok(oss.str());
}

HttpResponse HttpServer::handle_global_stats(const HttpRequest& req) {
    (void)req;
    auto gs = policy_manager_.global_stats();
    std::ostringstream oss;
    oss << "{"
        << "\"total_clients\":"     << gs.total_clients   << ","
        << "\"total_requests\":"    << gs.total_requests  << ","
        << "\"total_accepted\":"    << gs.total_accepted  << ","
        << "\"total_denied\":"      << gs.total_denied    << ","
        << "\"overall_accept_rate\":" << gs.overall_accept_rate
        << "}";
    return HttpResponse::ok(oss.str());
}

HttpResponse HttpServer::handle_benchmark(const HttpRequest& req) {
    benchmark::BenchmarkConfig cfg = benchmark::parse_benchmark_config(req.body);
    if (cfg.num_clients == 0 || cfg.requests_per_client == 0)
        return HttpResponse::bad_request("clients and requests_per_client must be > 0");

    benchmark::Benchmark bench(policy_manager_);
    auto result = bench.run(cfg);
    return HttpResponse::ok(result.to_json());
}

HttpResponse HttpServer::handle_health(const HttpRequest& req) {
    (void)req;
    auto gs = policy_manager_.global_stats();
    std::ostringstream oss;
    oss << "{"
        << "\"status\":\"healthy\","
        << "\"version\":\"1.0.0\","
        << "\"registered_clients\":" << gs.total_clients
        << "}";
    return HttpResponse::ok(oss.str());
}

} // namespace http
