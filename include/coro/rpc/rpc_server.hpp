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

class RpcServer
{
public:
    RpcServer(int port) : server_(port), port_(port) {}

public:
    template <typename Func>
    void register_handler(std::string_view method, Func fn)
    {
        map_invokers_[{method.data(), method.size()}] =
            [fn](std::string_view serialized_parameters, RpcPacket& resp_packet)
        {
            try {
                // Get function args type
                using args_tuple_type = typename function_traits<Func>::args_tuple_type;
                args_tuple_type args;

                // Deserialize parameters directly into the tuple
                simple_pack::unpack(serialized_parameters, args);

                auto res = std::apply(fn, args);
                
                // Serialize result
                auto vec = simple_pack::pack(res);
                resp_packet.set_payload(vec.data(), vec.size());
                resp_packet.set_error_code(0);
            } catch (const std::exception& e) {
                log::error("RPC Handler Error: {}", e.what());
                resp_packet.set_error_code(500); // Internal Error
            }
        };
    }

    void invoke(const RpcPacket& req, RpcPacket& resp)
    {
        resp.set_type(RpcPacket::RESPONSE);
        resp.set_id(req.id()); // Echo back the request ID
        
        auto it = map_invokers_.find(req.method());
        if (it == map_invokers_.end())
        {
            resp.set_error_code(RpcError::UnregisteredMethod);
            return;
        }

        // Invoke handler
        // Payload is binary data (from simple_pack)
        it->second(req.payload(), resp);
    }

    task<> run()
    {
        log::info("RpcServer listening on port {} ...", port_);
        while (true)
        {
            int client_fd = co_await server_.accept();

            if (client_fd > 0)
            {
                log::info("Accept a connection fd={}", client_fd);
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
    task<> handle_rpc(int fd)
    {
        io::net::tcp::tcp_connector stream(fd);
        RpcFramed                   rpc_framed{stream};

        while (true)
        {
            std::array<char, 4096> buf{}; 

            auto req_res = co_await rpc_framed.read_frame<RpcPacket>(buf);
            if (!req_res)
            {
                break;
            }

            RpcPacket req = std::move(req_res.value());
            RpcPacket resp;
            
            this->invoke(req, resp);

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
    std::unordered_map<std::string, std::function<void(std::string_view, RpcPacket&)>>
        map_invokers_;
};

} // namespace coro::rpc
