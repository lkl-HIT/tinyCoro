#pragma once

#include "coro/io/net/tcp/tcp.hpp"
#include "coro/io/net/buffer.hpp"
#include "coro/io/net/http/parser.hpp"
#include "coro/io/net/http/response.hpp"
#include "coro/task.hpp"
#include "coro/log.hpp"
#include <memory>
#include <atomic>
#include <functional>
#include <chrono>

namespace coro::io::net::http
{

class connection_manager
{
public:
    static connection_manager& instance()
    {
        static connection_manager instance;
        return instance;
    }

    void set_max_connections(size_t max) { m_max_connections = max; }
    
    bool can_accept() const
    {
        return m_count.load(std::memory_order_relaxed) < m_max_connections;
    }

    void add_connection(int /*fd*/)
    {
        m_count.fetch_add(1, std::memory_order_relaxed);
    }

    void remove_connection(int /*fd*/)
    {
        m_count.fetch_sub(1, std::memory_order_relaxed);
    }

    size_t count() const
    {
        return m_count.load(std::memory_order_relaxed);
    }

private:
    std::atomic<size_t> m_count{0};
    size_t m_max_connections{10000};
};

using request_handler_t = std::function<task<http_response>(const http_request&)>;

class http_connection : public std::enable_shared_from_this<http_connection>
{
public:
    http_connection(int fd, request_handler_t handler)
        : m_socket(fd)
        , m_buffer(4096)
        , m_handler(std::move(handler))
    {
    }

    ~http_connection()
    {
        connection_manager::instance().remove_connection(m_socket.sockfd());
    }

    task<> start(std::chrono::nanoseconds timeout = std::chrono::seconds(60))
    {
        auto self = shared_from_this();
        connection_manager::instance().add_connection(m_socket.sockfd());

        std::error_code ec;
        
        while (true)
        {
            auto write_span = m_buffer.prepare(4096);
            
            // Read with timeout
            // Assuming tcp_connector has read with timeout as discussed
            int n = co_await m_socket.read(
                write_span.data(), 
                write_span.size(), 
                timeout, 
                ec
            );

            if (ec)
            {
                if (ec == std::errc::timed_out)
                {
                    // Timeout
                }
                break;
            }

            if (n <= 0) break; // EOF

            m_buffer.commit(n);

            while (true)
            {
                auto [consumed, status] = m_parser.parse(m_buffer.data_string_view());
                
                if (status == http_parser::parse_status::error)
                {
                    // Bad Request
                    co_await send_error(http_status::BAD_REQUEST);
                    co_return;
                }

                if (status == http_parser::parse_status::complete)
                {
                    // Handle request
                    http_response resp = co_await m_handler(m_parser.request());
                    
                    // Send response
                    auto resp_buf = resp.to_buffer();
                    co_await m_socket.write(resp_buf.data(), resp_buf.size());

                    // Consume data and reset parser
                    m_buffer.consume(consumed);
                    m_parser.reset();
                    
                    // Check if we should close (HTTP/1.0 or Connection: close)
                    // Simple logic for now
                }
                else
                {
                    // Incomplete, break inner loop to read more data
                    // But if we consumed some data (e.g. part of body), we should consume it from buffer?
                    // The current parser implementation returns total consumed from start of passed data.
                    // If incomplete, it means it needs more data appended to what was passed.
                    // So we shouldn't consume partial data unless the parser supports it.
                    // My simple parser: returns total_consumed only on complete/error, or up to where it processed?
                    // Looking at parser.hpp:
                    // If incomplete, it returns total_consumed which tracks where it parsed up to.
                    // But the parser state is internal. 
                    // If I consume bytes from buffer, the next parse call will start with new data, but parser expects continuation?
                    // My parser keeps internal state.
                    // BUT: if I consume buffer, I lose the data I just parsed partially?
                    // If parser returns incomplete, I should NOT consume buffer yet, I should wait for more data.
                    // Unless the parser is "stream" parser which I designed it to be?
                    // My parser stores state.
                    // `ptr` starts at `data.data()`.
                    // If `incomplete`, it returns how much it advanced `ptr`.
                    // If I consume that, the next call `data` will start after that.
                    // But does the parser expect `data` to be the *rest* or does it expect to see the start again if it failed?
                    // Current parser implementation:
                    // It moves `m_state`.
                    // If I pass new data, it continues from `m_state`.
                    // So yes, I MUST consume the bytes that were successfully "parsed" (passed state transitions).
                    // `total_consumed` in my parser returns bytes processed.
                    // So I should consume it.
                    
                    m_buffer.consume(consumed);
                    break;
                }
                
                if (m_buffer.size() == 0) break;
            }
        }

        co_await m_socket.close();
    }

private:
    task<> send_error(http_status status)
    {
        http_response resp;
        resp.set_status(status);
        resp.set_body("Error");
        auto buf = resp.to_buffer();
        co_await m_socket.write(buf.data(), buf.size());
    }

    io::net::tcp::tcp_connector m_socket;
    io::net::buffer m_buffer;
    http_parser m_parser;
    request_handler_t m_handler;
};

} // namespace coro::io::net::http

