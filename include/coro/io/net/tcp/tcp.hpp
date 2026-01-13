#pragma once

#include <arpa/inet.h>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include "config.h"
#include "coro/timeout_storage.hpp"
#include "coro/io/base_io_type.hpp"
#include "coro/io/io_awaiter.hpp"

namespace coro::io::net::tcp
{

class tcp_connector
{
public:
    explicit tcp_connector(int sockfd) noexcept : m_sockfd(sockfd), m_original_fd(sockfd), m_sqe_flag(0)
    {
        m_fixed_fd.assign(m_sockfd, m_sqe_flag);
    }

    tcp_read_awaiter read(char* buf, size_t len, int io_flags = 0) noexcept
    {
        return tcp_read_awaiter(m_sockfd, buf, len, io_flags, m_sqe_flag);
    }

    //
    //添加带超时版本
    tcp_read_awaiter read(char* buf, size_t len, std::chrono::nanoseconds timeout, int io_flags = 0) noexcept
    {
        return tcp_read_awaiter(m_sockfd, buf, len, timeout, io_flags, m_sqe_flag);
    }
    
    //添加错误码 + 超时版本
    tcp_read_awaiter read(char* buf, size_t len, std::chrono::nanoseconds timeout, std::error_code& ec, int io_flags = 0) noexcept
    {
        auto awaiter = tcp_read_awaiter(m_sockfd, buf, len, timeout, io_flags, m_sqe_flag);
        awaiter.set_error_ptr(&ec); // 注入 ec
        return awaiter;
    }

    
    //
    tcp_write_awaiter write(char* buf, size_t len, int io_flags = 0) noexcept
    {
        return tcp_write_awaiter(m_sockfd, buf, len, io_flags, m_sqe_flag);
    }

    //添加带超时版本
    tcp_write_awaiter write(char* buf, size_t len, std::chrono::nanoseconds timeout, int io_flags = 0) noexcept
    {
        return tcp_write_awaiter(m_sockfd, buf, len, timeout, io_flags, m_sqe_flag);
    }

    //超时+控制码
    tcp_write_awaiter write(char* buf, size_t len, std::chrono::nanoseconds timeout, std::error_code& ec, int io_flags = 0) noexcept
    {
        auto awaiter = tcp_write_awaiter(m_sockfd, buf, len, timeout, io_flags, m_sqe_flag);
        awaiter.set_error_ptr(&ec); // 注入 ec
        return awaiter;
    }

    
    // close() must use original sock fd
    tcp_close_awaiter close() noexcept
    {
        m_fixed_fd.return_back();
        return tcp_close_awaiter(m_original_fd);
    }

    //
    int sockfd() const noexcept { return m_sockfd; }

private:
    int       m_sockfd;      // Can be converted to fix fd
    const int m_original_fd; // original sock fd

    detail::fixed_fds m_fixed_fd;
    int               m_sqe_flag;
};

class tcp_server
{
public:
    explicit tcp_server(int port = ::coro::config::kDefaultPort) noexcept : tcp_server(nullptr, port) {}

    tcp_server(const char* addr, int port) noexcept;

    tcp_accept_awaiter accept(int io_flags = 0) noexcept;

private:
    int         m_listenfd;
    int         m_port;
    sockaddr_in m_servaddr;

    detail::fixed_fds m_fixed_fd;
    int               m_sqe_flag{0};
};

class tcp_client
{
public:
    tcp_client(const char* addr, int port) noexcept;

    tcp_connect_awaiter connect() noexcept;

    

private:
    int         m_clientfd;
    int         m_port;
    sockaddr_in m_servaddr;
};

}; // namespace coro::io::net::tcp
