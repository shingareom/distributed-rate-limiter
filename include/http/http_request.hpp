#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace http {

/**
 * Parsed HTTP Request
 *
 * Holds method, path, headers, query params, and body
 * parsed from a raw socket read buffer.
 */
struct HttpRequest {
    std::string method;   ///< GET, POST, DELETE, PUT, PATCH
    std::string path;     ///< e.g. /policy/client1
    std::string version;  ///< HTTP/1.1
    std::string body;

    std::unordered_map<std::string, std::string> headers;
    std::unordered_map<std::string, std::string> query_params;

    /// Extract path segments for route matching, e.g. /policy/foo → ["policy","foo"]
    std::vector<std::string> path_segments() const;

    /// Get header value (case-insensitive key)
    std::string header(const std::string& key) const;

    bool is_valid() const { return !method.empty() && !path.empty(); }
};

/**
 * Parse an HTTP/1.1 request from raw buffer.
 * @return parsed HttpRequest (check is_valid())
 */
HttpRequest parse_request(const std::string& raw);

} // namespace http
