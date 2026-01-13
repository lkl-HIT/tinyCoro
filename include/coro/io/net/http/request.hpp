#pragma once

#include "coro/io/net/http/common.hpp"
#include <string>
#include <unordered_map>
#include <vector>

namespace coro::io::net::http
{

class http_request
{
public:
    http_request() = default;

    void set_method(http_method method) { m_method = method; }
    http_method method() const { return m_method; }

    void set_version(http_version version) { m_version = version; }
    http_version version() const { return m_version; }

    void set_url(std::string url) { m_url = std::move(url); }
    const std::string& url() const { return m_url; }

    void add_header(std::string key, std::string value)
    {
        m_headers.emplace(std::move(key), std::move(value));
    }

    bool has_header(const std::string& key) const
    {
        return m_headers.count(key) > 0;
    }

    const std::string& get_header(const std::string& key) const
    {
        static const std::string empty;
        auto it = m_headers.find(key);
        if (it != m_headers.end()) {
            return it->second;
        }
        return empty;
    }

    const std::unordered_map<std::string, std::string>& headers() const { return m_headers; }

    void set_body(std::string body) { m_body = std::move(body); }
    const std::string& body() const { return m_body; }

private:
    http_method m_method{http_method::GET};
    http_version m_version{http_version::HTTP_1_1};
    std::string m_url;
    std::unordered_map<std::string, std::string> m_headers;
    std::string m_body;
};

} // namespace coro::io::net::http

