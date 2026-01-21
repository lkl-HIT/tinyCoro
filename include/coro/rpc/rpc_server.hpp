#pragma once

#include "coro/io/net/tcp/tcp.hpp"
#include "coro/log.hpp"
#include "coro/rpc/function_traits.hpp"
#include "coro/rpc/rpc_protocol.hpp"
#include "coro/scheduler.hpp"
#include "coro/rpc/simple_pack.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace coro::rpc
{

/**
 * @brief RPC 服务端
 * 负责监听端口、接收请求、分发调用并返回结果。
 */
class RpcServer
{
public:
    RpcServer(int port) : server_(port), port_(port) {}

public:
    /**
     * @brief 注册 RPC 方法
     * @tparam Func 函数类型
     * @param method 方法名
     * @param fn 函数指针或对象
     */
    template <typename Func>
    void register_handler(std::string_view method, Func fn)
    {
        // 使用 Lambda 封装具体的函数调用逻辑
        map_invokers_[{method.data(), method.size()}] =
            [fn](std::string_view serialized_parameters, RpcPacket& resp_packet)
        {
            try {
                // 1. 获取函数参数类型的 Tuple
                using args_tuple_type = typename function_traits<Func>::args_tuple_type;
                args_tuple_type args;

                // 2. 反序列化参数
                simple_pack::unpack(serialized_parameters, args);

                // 3. 调用函数
                auto res = std::apply(fn, args);
                
                // 4. 序列化返回值并设置到响应包中
                auto vec = simple_pack::pack(res);
                resp_packet.set_payload(vec.data(), vec.size());
                resp_packet.set_error_code(0);
            } catch (const std::exception& e) {
                log::error("RPC Handler Error: {}", e.what());
                resp_packet.set_error_code(500); // Internal Error
            }
        };
    }

    /**
     * @brief 调用具体的处理函数
     * @param req 请求包
     * @param resp 响应包（输出参数）
     */
    void invoke(const RpcPacket& req, RpcPacket& resp)
    {
        resp.set_type(RpcPacket::RESPONSE);
        resp.set_id(req.id()); // 回显请求 ID
        
        auto it = map_invokers_.find(req.method());
        if (it == map_invokers_.end())
        {
            resp.set_error_code(RpcError::UnregisteredMethod);
            return;
        }

        // 调用注册的 Lambda
        it->second(req.payload(), resp);
    }

    /**
     * @brief 启动服务器 loop
     */
    task<> run()
    {
        log::info("RpcServer listening on port {} ...", port_);
        while (true)
        {
            // 循环 accept
            int client_fd = co_await server_.accept();

            if (client_fd > 0)
            {
                log::info("Accept a connection fd={}", client_fd);
                // 为每个连接启动一个协程处理
                submit_to_scheduler(handle_rpc(client_fd));
            }
            else
            {
                log::error("Accept failed");
                break;
            }
        }
    }

private:
    /**
     * @brief 处理单个连接的 RPC 请求循环
     */
    task<> handle_rpc(int fd)
    {
        io::net::tcp::tcp_connector stream(fd);
        RpcFramed                   rpc_framed{stream};

        while (true)
        {
            std::array<char, 4096> buf{}; 

            // 1. 读取请求
            auto req_res = co_await rpc_framed.read_frame<RpcPacket>(buf);
            if (!req_res)
            {
                // 连接关闭或错误
                break;
            }

            RpcPacket req = std::move(req_res.value());
            RpcPacket resp;
            
            // 2. 处理请求
            this->invoke(req, resp);

            // 3. 发送响应
            auto res = co_await rpc_framed.write_frame(resp);
            if (!res)
            {
                log::error("{}", res.error().message());
                break;
            }
        }
        co_await stream.close();
    }

private:
    io::net::tcp::tcp_server server_;
    int                      port_;
    // 方法名 -> 处理函数的映射
    std::unordered_map<std::string, std::function<void(std::string_view, RpcPacket&)>>
        map_invokers_;
};

} // namespace coro::rpc
