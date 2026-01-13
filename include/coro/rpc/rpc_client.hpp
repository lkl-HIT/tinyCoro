#pragma once

#include "coro/io/net/tcp/tcp.hpp"
#include "coro/log.hpp"
#include "coro/rpc/rpc_protocol.hpp"

#include <array>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace coro::rpc
{

class RpcClient
{
private:
    explicit RpcClient(int fd) : stream_(fd) {}

public:
    RpcClient(RpcClient&&)            = default;
    RpcClient& operator=(RpcClient&&) = default;
    RpcClient(const RpcClient&)       = delete;
    RpcClient& operator=(const RpcClient&) = delete;

    static auto connect(const char* host, int port) -> task<RpcResult<RpcClient>>
    {
        io::net::tcp::tcp_client client(host, port);
        int                      fd = co_await client.connect();
        if (fd <= 0)
        {
            log::error("Connect failed to {}:{}", host, port);
            co_return std::unexpected{make_rpc_error(RpcError::ConnectFailed)};
        }
        co_return RpcClient{fd};
    }

    template <typename Ret, typename... Args>
    auto call(std::string_view method_name, Args&&... args) -> task<RpcResult<Ret>>
    {
        RpcFramed              rpc_framed{stream_};
        std::array<char, 1024> buf{};

        std::ostringstream oss;
        oss << method_name << ' ';
        ((oss << args << ' '), ...);
        auto payload = oss.str();
        if (!payload.empty())
        {
            payload.pop_back();
        }

        RpcMessage req{payload};
        auto       res = co_await rpc_framed.write_frame<RpcMessage>(req);
        if (!res)
        {
            log::error("{}", res.error().message());
            co_return std::unexpected{make_rpc_error(RpcError::WriteFrameFailed)};
        }

        auto resp = co_await rpc_framed.read_frame<RpcMessage>(buf);
        if (!resp)
        {
            log::error("{}", resp.error().message());
            co_return std::unexpected{make_rpc_error(RpcError::ReadFrameFailed)};
        }

        auto data = resp.value().payload;
        co_return deserialize<Ret>(data);
    }

    auto close() -> task<void> { co_await stream_.close(); }

private:
    io::net::tcp::tcp_connector stream_;
};

} // namespace coro::rpc
