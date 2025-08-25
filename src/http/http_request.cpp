#include "http/http_request.hpp"
#include <sstream>
#include <algorithm>
#include <cctype>

namespace http {

// ── Helpers ────────────────────────────────────────────────────────────────────

static std::string trim(const std::string& s) {
    size_t l = s.find_first_not_of(" \t\r\n");
    size_t r = s.find_last_not_of(" \t\r\n");
    if (l == std::string::npos) return "";
    return s.substr(l, r - l + 1);
}

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

static std::string url_decode(const std::string& encoded) {
    std::string result;
    for (size_t i = 0; i < encoded.size(); ++i) {
        if (encoded[i] == '%' && i + 2 < encoded.size()) {
            std::string hex = encoded.substr(i + 1, 2);
            result += static_cast<char>(std::stoi(hex, nullptr, 16));
            i += 2;
        } else if (encoded[i] == '+') {
            result += ' ';
        } else {
            result += encoded[i];
        }
    }
    return result;
}

static void parse_query_string(const std::string& qs,
                                std::unordered_map<std::string, std::string>& out) {
    std::istringstream ss(qs);
    std::string token;
    while (std::getline(ss, token, '&')) {
        auto eq = token.find('=');
        if (eq == std::string::npos) continue;
        out[url_decode(token.substr(0, eq))] = url_decode(token.substr(eq + 1));
    }
}

// ── Parser ─────────────────────────────────────────────────────────────────────

HttpRequest parse_request(const std::string& raw) {
    HttpRequest req;
    if (raw.empty()) return req;

    std::istringstream stream(raw);
    std::string line;

    // Request line: METHOD PATH HTTP/1.1
    if (!std::getline(stream, line)) return req;
    line = trim(line);

    std::istringstream rl(line);
    rl >> req.method >> req.path >> req.version;
    if (req.method.empty() || req.path.empty()) return req;

    // Split path and query string
    auto q_pos = req.path.find('?');
    if (q_pos != std::string::npos) {
        parse_query_string(req.path.substr(q_pos + 1), req.query_params);
        req.path = req.path.substr(0, q_pos);
    }

    // Headers
    while (std::getline(stream, line) && !trim(line).empty()) {
        auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string key = to_lower(trim(line.substr(0, colon)));
        std::string val = trim(line.substr(colon + 1));
        req.headers[key] = val;
    }

    // Body (remainder)
    std::string body;
    std::string part;
    while (std::getline(stream, part)) {
        body += part + "\n";
    }
    req.body = trim(body);

    return req;
}

// ── Member functions ───────────────────────────────────────────────────────────

std::vector<std::string> HttpRequest::path_segments() const {
    std::vector<std::string> segments;
    std::istringstream ss(path);
    std::string seg;
    while (std::getline(ss, seg, '/')) {
        if (!seg.empty()) segments.push_back(seg);
    }
    return segments;
}

std::string HttpRequest::header(const std::string& key) const {
    std::string lower_key = key;
    std::transform(lower_key.begin(), lower_key.end(), lower_key.begin(), ::tolower);
    auto it = headers.find(lower_key);
    return (it != headers.end()) ? it->second : "";
}

} // namespace http
