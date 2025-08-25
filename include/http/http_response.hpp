#pragma once

#include <string>
#include <unordered_map>

namespace http {

/**
 * HTTP Response builder
 *
 * Constructs a complete HTTP/1.1 response string ready to send over a socket.
 */
class HttpResponse {
public:
    explicit HttpResponse(int status_code = 200);

    HttpResponse& set_status(int code, const std::string& reason = "");
    HttpResponse& set_header(const std::string& key, const std::string& value);
    HttpResponse& set_body(const std::string& body);
    HttpResponse& set_json(const std::string& json_body);

    /// Serialise to full HTTP/1.1 response string
    std::string to_string() const;

    // Convenience factories
    static HttpResponse ok(const std::string& json_body);
    static HttpResponse created(const std::string& json_body);
    static HttpResponse bad_request(const std::string& message);
    static HttpResponse not_found(const std::string& message);
    static HttpResponse too_many_requests(int64_t retry_after_ms);
    static HttpResponse internal_error(const std::string& message);

private:
    static std::string reason_phrase(int code);

    int         status_code_;
    std::string reason_;
    std::string body_;
    std::unordered_map<std::string, std::string> headers_;
};

} // namespace http
