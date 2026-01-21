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
#include <memory>
#include <vector>
#include <mutex>
#include <deque>

namespace coro::rpc
{

/**
 * @brief RPC 客户端
 * 提供同步的 RPC 调用接口 (send -> wait -> recv)。
 * 支持超时控制。
 * 对象通过 shared_ptr 管理，配合连接池使用。
 */
class RpcClient
{
public:
    explicit RpcClient(int fd) : stream_(fd), next_id_(1) {}

    // 禁止拷贝和赋值，只允许移动构造 (用于初始化 shared_ptr)
    // 注意：tcp_connector 实际上也不支持移动，所以最好直接在堆上构造
    RpcClient(const RpcClient&)            = delete;
    RpcClient& operator=(const RpcClient&) = delete;
    RpcClient(RpcClient&&)                 = delete;
    RpcClient& operator=(RpcClient&&)      = delete;

    /**
     * @brief 建立到服务器的连接
     * @param host 主机地址
     * @param port 端口
     * @return 连接成功的 RpcClient 智能指针
     */
    static auto connect(const char* host, int port) -> task<RpcResult<std::shared_ptr<RpcClient>>>
    {
        io::net::tcp::tcp_client client(host, port);
        int                      fd = co_await client.connect();
        if (fd <= 0)
        {
            log::error("Connect failed to {}:{}", host, port);
            co_return std::unexpected{make_rpc_error(RpcError::ConnectFailed)};
        }
        co_return std::make_shared<RpcClient>(fd);
    }

    /**
     * @brief 发起 RPC 调用 (无限超时)
     */
    template <typename Ret, typename... Args>
    auto call(std::string_view method_name, Args&&... args) -> task<RpcResult<Ret>>
    {
        return call_with_timeout<Ret>(std::chrono::seconds(0), method_name, std::forward<Args>(args)...);
    }

    /**
     * @brief 发起 RPC 调用 (带超时)
     * @param timeout 超时时间
     * @param method_name 方法名
     * @param args 参数列表
     * @return 调用结果
     */
    template <typename Ret, typename... Args>
    auto call_with_timeout(std::chrono::nanoseconds timeout, std::string_view method_name, Args&&... args) -> task<RpcResult<Ret>>
    {
        RpcFramed              rpc_framed{stream_};
        std::array<char, 4096> buf{};

        // 1. 构造请求包
        RpcPacket req;
        req.set_type(RpcPacket::REQUEST);
        req.set_id(next_id_++);
        req.set_method(std::string(method_name));
        
        // 使用 simple_pack 将参数序列化为二进制
        auto payload_vec = simple_pack::pack(std::forward<Args>(args)...);
        req.set_payload(payload_vec.data(), payload_vec.size());

        // 2. 发送请求
        auto res = co_await rpc_framed.write_frame(req, timeout);
        if (!res)
        {
            // log::error("{}", res.error().message());
            co_return std::unexpected{res.error()};
        }

        // 3. 接收响应
        auto resp_res = co_await rpc_framed.read_frame<RpcPacket>(buf, timeout);
        if (!resp_res)
        {
            // log::error("{}", resp_res.error().message());
            co_return std::unexpected{resp_res.error()};
        }
        
        RpcPacket resp = std::move(resp_res.value());

        // 4. 检查业务错误码
        if (resp.error_code() != 0) {
             co_return std::unexpected{make_rpc_error(resp.error_code())};
        }

        // 5. 反序列化返回值
        Ret val;
        try {
            simple_pack::unpack(resp.payload(), val);
        } catch (...) {
            co_return std::unexpected{make_rpc_error(RpcError::PackError)};
        }
        co_return val;
    }

    /**
     * @brief 关闭连接
     */
    auto close() -> task<void> { co_await stream_.close(); }

private:
    io::net::tcp::tcp_connector stream_;
    std::atomic<uint32_t>       next_id_;
};

/**
 * @brief RPC 连接池
 * 管理一组 RpcClient 连接，支持复用和自动创建。
 */
class RpcClientPool
{
public:
    RpcClientPool(std::string host, int port, size_t max_size = 10)
        : host_(std::move(host)), port_(port), max_size_(max_size) {}

    ~RpcClientPool() {
        // Pool 析构时会自动释放 shared_ptr，从而关闭连接
    }

    /**
     * @brief 获取一个可用连接
     * 如果池中有空闲连接，直接返回。
     * 否则，建立新连接并返回。
     * @return RpcClient 连接
     */
    auto acquire() -> task<RpcResult<std::shared_ptr<RpcClient>>>
    {
        std::shared_ptr<RpcClient> client;
        {
            std::lock_guard lock(mutex_);
            if (!pool_.empty()) {
                client = pool_.back();
                pool_.pop_back();
            }
        }

        if (client) {
            // TODO: 这里可以增加心跳检查，确保取出的连接是活的
            co_return client;
        }

        // 创建新连接
        auto res = co_await RpcClient::connect(host_.c_str(), port_);
        co_return res;
    }

    /**
     * @brief 归还连接
     * @param client 要归还的连接
     */
    void release(std::shared_ptr<RpcClient> client)
    {
        if (!client) return;
        std::lock_guard lock(mutex_);
        if (pool_.size() < max_size_) {
            pool_.push_back(client);
        } else {
            // 池子满了，丢弃连接（自动析构关闭）
        }
    }

    /**
     * @brief RAII 连接守卫
     * 自动在作用域结束时归还连接。
     */
    struct ConnectionGuard {
        RpcClientPool& pool;
        std::shared_ptr<RpcClient> client;
        
        ConnectionGuard(RpcClientPool& p, std::shared_ptr<RpcClient> c) : pool(p), client(c) {}
        ~ConnectionGuard() { pool.release(client); }
        
        RpcClient* operator->() { return client.get(); }
        RpcClient& operator*() { return *client; }
    };

    /**
     * @brief 获取连接守卫
     */
    auto acquire_guard() -> task<RpcResult<ConnectionGuard>> {
        auto res = co_await acquire();
        if (!res) co_return std::unexpected{res.error()};
        co_return ConnectionGuard{*this, res.value()};
    }

private:
    std::string host_;
    int         port_;
    size_t      max_size_;
    std::vector<std::shared_ptr<RpcClient>> pool_;
    std::mutex mutex_;
};

} // namespace coro::rpc
