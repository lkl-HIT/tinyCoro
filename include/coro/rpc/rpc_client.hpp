#pragma once

#include "coro/io/net/tcp/tcp.hpp"
#include "coro/log.hpp"
#include "coro/rpc/rpc_protocol.hpp"
#include "coro/rpc/simple_pack.hpp"

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <atomic>

namespace coro::rpc
{

class RpcClient
{
private:
    explicit RpcClient(int fd) : stream_(fd), next_id_(1) {}

public:
    // 自定义移动构造函数
    RpcClient(RpcClient&& other) noexcept 
        : stream_(std::move(other.stream_)), next_id_(other.next_id_.load()) {}

    // 删除移动赋值运算符 (因为 tcp_connector 含 const 成员不可赋值)
    RpcClient& operator=(RpcClient&&) = delete;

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
        std::array<char, 4096> buf{};

        // 1. Construct Request Packet
        RpcPacket req;
        req.set_type(RpcPacket::REQUEST);
        req.set_id(next_id_++);
        req.set_method(std::string(method_name));
        
        auto payload_vec = simple_pack::pack(std::forward<Args>(args)...);
        req.set_payload(payload_vec.data(), payload_vec.size());

        // 2. Send
        auto res = co_await rpc_framed.write_frame(req);
        if (!res)
        {
            log::error("{}", res.error().message());
            co_return std::unexpected{make_rpc_error(RpcError::WriteFrameFailed)};
        }

        // 3. Receive
        auto resp_res = co_await rpc_framed.read_frame<RpcPacket>(buf);
        if (!resp_res)
        {
            log::error("{}", resp_res.error().message());
            co_return std::unexpected{make_rpc_error(RpcError::ReadFrameFailed)};
        }
        
        RpcPacket resp = std::move(resp_res.value());

        // 4. Check Error
        if (resp.error_code() != 0) {
             co_return std::unexpected{make_rpc_error(resp.error_code())};
        }

        // 5. Deserialize Result
        Ret val;
        try {
            simple_pack::unpack(resp.payload(), val);
        } catch (...) {
            co_return std::unexpected{make_rpc_error(RpcError::PackError)};
        }
        co_return val;
    }

    auto close() -> task<void> { co_await stream_.close(); }

private:
    io::net::tcp::tcp_connector stream_;
    std::atomic<uint32_t>       next_id_;
};

} // namespace coro::rpc
