#pragma once

#include "coro/io/net/tcp/tcp.hpp"
#include "coro/io/net/http/connection.hpp"
#include "coro/scheduler.hpp"
#include "coro/task.hpp"

namespace coro::io::net::http
{

class http_server
{
public:
    http_server(int port, request_handler_t handler)
        : m_port(port)
        , m_handler(std::move(handler))
        , m_server(port)
    {
    }

    task<> serve()
    {
        while (true)
        {
            int fd = co_await m_server.accept();
            if (fd < 0) continue;

            if (!connection_manager::instance().can_accept())
            {
                // Reject connection
                io::net::tcp::tcp_connector(fd).close(); // Fire and forget? Need co_await but we are in loop.
                // Ideally: co_await io::net::tcp::tcp_connector(fd).close();
                // But creating a temporary connector just to close is fine if close() is async.
                // The current close() returns an awaiter. If we don't await it, it might not run properly?
                // For simplicity, let's just close(fd) using system call? 
                // No, better stick to async.
                // spawn a task to close it?
                coro::scheduler::submit(close_connection(fd));
                continue;
            }

            auto conn = std::make_shared<http_connection>(fd, m_handler);
            coro::scheduler::submit(conn->start());
        }
    }

private:
    task<> close_connection(int fd)
    {
        co_await io::net::tcp::tcp_connector(fd).close();
    }

    int m_port;
    request_handler_t m_handler;
    io::net::tcp::tcp_server m_server;
};

} // namespace coro::io::net::http

