#pragma once

#include "coro/io/net/http/common.hpp"
#include "coro/io/net/http/request.hpp"
#include <string_view>
#include <algorithm>
#include <charconv>

namespace coro::io::net::http
{

class http_parser
{
public:
    enum class parse_status
    {
        complete,
        incomplete,
        error
    };

    http_parser() = default;

    void reset()
    {
        m_state = state::method_start;
        m_request = http_request{};
        m_content_length = 0;
        m_body_read = 0;
    }

    // Returns number of bytes consumed and status
    std::pair<size_t, parse_status> parse(std::string_view data)
    {
        size_t total_consumed = 0;
        const char* ptr = data.data();
        const char* end = data.data() + data.size();

        while (ptr < end && m_state != state::complete)
        {
            switch (m_state)
            {
                case state::method_start:
                {
                    // Simple logic: find first space
                    const char* space = std::find(ptr, end, ' ');
                    if (space == end) return {total_consumed, parse_status::incomplete};

                    std::string_view method_str(ptr, space - ptr);
                    m_request.set_method(parse_method(method_str));
                    
                    ptr = space + 1;
                    total_consumed += method_str.size() + 1;
                    m_state = state::url;
                    break;
                }
                case state::url:
                {
                    const char* space = std::find(ptr, end, ' ');
                    if (space == end) return {total_consumed, parse_status::incomplete};

                    std::string_view url_str(ptr, space - ptr);
                    m_request.set_url(std::string(url_str));

                    ptr = space + 1;
                    total_consumed += url_str.size() + 1;
                    m_state = state::version;
                    break;
                }
                case state::version:
                {
                    const char* crlf = find_crlf(ptr, end);
                    if (!crlf) return {total_consumed, parse_status::incomplete};

                    std::string_view ver_str(ptr, crlf - ptr);
                    m_request.set_version(parse_version(ver_str));

                    ptr = crlf + 2; // skip \r\n
                    total_consumed += ver_str.size() + 2;
                    m_state = state::header_key;
                    break;
                }
                case state::header_key:
                {
                    // Check for empty line (end of headers)
                    if (ptr + 1 < end && ptr[0] == '\r' && ptr[1] == '\n')
                    {
                        ptr += 2;
                        total_consumed += 2;
                        
                        // Check Content-Length for body
                        if (m_request.has_header("Content-Length"))
                        {
                            try {
                                m_content_length = std::stoull(m_request.get_header("Content-Length"));
                            } catch (...) {
                                return {total_consumed, parse_status::error};
                            }
                        }
                        
                        if (m_content_length > 0)
                        {
                            m_state = state::body;
                        }
                        else
                        {
                            m_state = state::complete;
                            return {total_consumed, parse_status::complete};
                        }
                        break;
                    }

                    const char* colon = std::find(ptr, end, ':');
                    if (colon == end) return {total_consumed, parse_status::incomplete};

                    m_current_header_key = std::string(ptr, colon - ptr);
                    
                    ptr = colon + 1;
                    total_consumed += m_current_header_key.size() + 1;
                    m_state = state::header_value;
                    break;
                }
                case state::header_value:
                {
                    const char* crlf = find_crlf(ptr, end);
                    if (!crlf) return {total_consumed, parse_status::incomplete};

                    // trim leading spaces
                    const char* val_start = ptr;
                    while (val_start < crlf && *val_start == ' ') val_start++;

                    std::string val_str(val_start, crlf - val_start);
                    m_request.add_header(std::move(m_current_header_key), std::move(val_str));

                    size_t consumed = (crlf - ptr) + 2;
                    ptr += consumed;
                    total_consumed += consumed;
                    m_state = state::header_key;
                    break;
                }
                case state::body:
                {
                    size_t available = end - ptr;
                    size_t needed = m_content_length - m_body_read;
                    size_t to_read = std::min(available, needed);

                    m_current_body.append(ptr, to_read);
                    ptr += to_read;
                    total_consumed += to_read;
                    m_body_read += to_read;

                    if (m_body_read >= m_content_length)
                    {
                        m_request.set_body(std::move(m_current_body));
                        m_state = state::complete;
                        return {total_consumed, parse_status::complete};
                    }
                    
                    // If we need more data, loop ends and returns incomplete
                    break;
                }
                case state::complete:
                    return {total_consumed, parse_status::complete};
            }
        }

        if (m_state == state::complete)
            return {total_consumed, parse_status::complete};
            
        return {total_consumed, parse_status::incomplete};
    }

    const http_request& request() const { return m_request; }
    bool is_complete() const { return m_state == state::complete; }

private:
    enum class state
    {
        method_start,
        url,
        version,
        header_key,
        header_value,
        body,
        complete
    };

    state m_state{state::method_start};
    http_request m_request;
    std::string m_current_header_key;
    std::string m_current_body;
    size_t m_content_length{0};
    size_t m_body_read{0};

    const char* find_crlf(const char* start, const char* end)
    {
        for (const char* p = start; p < end - 1; ++p)
        {
            if (*p == '\r' && *(p+1) == '\n') return p;
        }
        return nullptr;
    }

    http_method parse_method(std::string_view sv)
    {
        if (sv == "GET") return http_method::GET;
        if (sv == "POST") return http_method::POST;
        if (sv == "PUT") return http_method::PUT;
        if (sv == "DELETE") return http_method::DELETE;
        if (sv == "HEAD") return http_method::HEAD;
        if (sv == "OPTIONS") return http_method::OPTIONS;
        return http_method::UNKNOWN;
    }

    http_version parse_version(std::string_view sv)
    {
        if (sv == "HTTP/1.1") return http_version::HTTP_1_1;
        if (sv == "HTTP/1.0") return http_version::HTTP_1_0;
        return http_version::UNKNOWN;
    }
};

} // namespace coro::io::net::http

