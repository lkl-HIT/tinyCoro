#pragma once

#include "coro/io/net/http/common.hpp"
#include <string>
#include <unordered_map>
#include <vector>
#include <sstream>

namespace coro::io::net::http
{

class http_response
{
public:
    http_response() = default;

    void set_status(http_status status) { m_status = status; }
    http_status status() const { return m_status; }

    void set_version(http_version version) { m_version = version; }
    http_version version() const { return m_version; }

    void add_header(std::string key, std::string value)
    {
        m_headers.emplace(std::move(key), std::move(value));
    }

    void set_body(std::string body)
    {
        m_body = std::move(body);
        add_header("Content-Length", std::to_string(m_body.size()));
    }

    std::string to_string() const
    {
        std::stringstream ss;
        ss << coro::io::net::http::to_string(m_version) << " " << static_cast<int>(m_status) << " " << coro::io::net::http::to_string(m_status) << "\r\n";
        
        for (const auto& [key, value] : m_headers)
        {
            ss << key << ": " << value << "\r\n";
        }
        
        ss << "\r\n";
        ss << m_body;
        
        return ss.str();
    }

    // Prepare buffer for sending (avoiding copy if possible, but stringstream is easy)
    std::vector<char> to_buffer() const
    {
        std::string s = to_string();
        return std::vector<char>(s.begin(), s.end());
    }

private:
    http_status m_status{http_status::OK};
    http_version m_version{http_version::HTTP_1_1};
    std::unordered_map<std::string, std::string> m_headers;
    std::string m_body;
};

} // namespace coro::io::net::http

