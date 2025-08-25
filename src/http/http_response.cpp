#include "http/http_response.hpp"
#include <sstream>

namespace http {

// ── Constructor ────────────────────────────────────────────────────────────────

HttpResponse::HttpResponse(int status_code)
    : status_code_(status_code)
    , reason_(reason_phrase(status_code))
{
    headers_["Server"]     = "RateLimiter/1.0";
    headers_["Connection"] = "close";
}

// ── Setters (fluent API) ───────────────────────────────────────────────────────

HttpResponse& HttpResponse::set_status(int code, const std::string& reason) {
    status_code_ = code;
    reason_      = reason.empty() ? reason_phrase(code) : reason;
    return *this;
}

HttpResponse& HttpResponse::set_header(const std::string& key, const std::string& value) {
    headers_[key] = value;
    return *this;
}

HttpResponse& HttpResponse::set_body(const std::string& body) {
    body_ = body;
    return *this;
}

HttpResponse& HttpResponse::set_json(const std::string& json_body) {
    body_ = json_body;
    headers_["Content-Type"] = "application/json";
    return *this;
}

// ── Serialiser ─────────────────────────────────────────────────────────────────

std::string HttpResponse::to_string() const {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << status_code_ << " " << reason_ << "\r\n";
    oss << "Content-Length: " << body_.size() << "\r\n";
    for (auto& [k, v] : headers_) {
        oss << k << ": " << v << "\r\n";
    }
    oss << "\r\n" << body_;
    return oss.str();
}

// ── Convenience factories ──────────────────────────────────────────────────────

HttpResponse HttpResponse::ok(const std::string& json_body) {
    return HttpResponse(200).set_json(json_body);
}

HttpResponse HttpResponse::created(const std::string& json_body) {
    return HttpResponse(201).set_json(json_body);
}

HttpResponse HttpResponse::bad_request(const std::string& message) {
    std::string body = "{\"error\":\"" + message + "\",\"status\":400}";
    return HttpResponse(400).set_json(body);
}

HttpResponse HttpResponse::not_found(const std::string& message) {
    std::string body = "{\"error\":\"" + message + "\",\"status\":404}";
    return HttpResponse(404).set_json(body);
}

HttpResponse HttpResponse::too_many_requests(int64_t retry_after_ms) {
    std::string body = "{\"error\":\"Rate limit exceeded\",\"status\":429,"
                       "\"retry_after_ms\":" + std::to_string(retry_after_ms) + "}";
    HttpResponse r(429);
    r.set_json(body);
    r.set_header("Retry-After", std::to_string(retry_after_ms / 1000));
    r.set_header("X-RateLimit-Retry-After-Ms", std::to_string(retry_after_ms));
    return r;
}

HttpResponse HttpResponse::internal_error(const std::string& message) {
    std::string body = "{\"error\":\"" + message + "\",\"status\":500}";
    return HttpResponse(500).set_json(body);
}

// ── Reason phrase lookup ───────────────────────────────────────────────────────

std::string HttpResponse::reason_phrase(int code) {
    switch (code) {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 429: return "Too Many Requests";
        case 500: return "Internal Server Error";
        default:  return "Unknown";
    }
}

} // namespace http
