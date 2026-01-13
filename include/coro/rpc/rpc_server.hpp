#pragma once

#include "coro/io/net/tcp/tcp.hpp"
#include "coro/log.hpp"
#include "coro/rpc/function_traits.hpp"
#include "coro/rpc/rpc_protocol.hpp"
#include "coro/scheduler.hpp"

#include <functional>
#include <sstream>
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
            [fn](std::string_view serialized_parameters, std::string& result)
        {
            // Get function args type
            using args_tuple_type = typename function_traits<Func>::args_tuple_type;
            args_tuple_type args;

            std::istringstream iss({serialized_parameters.data(), serialized_parameters.size()});
            std::apply([&iss](auto&... arg) { ((iss >> arg), ...); }, args);

            auto res = std::apply(fn, args);
            result   = serialize(res);
        };
    }

    auto invoke(std::string_view payload) -> RpcResult<std::string>
    {
        std::istringstream iss{{payload.data(), payload.size()}};
        std::string        method;
        iss >> method;
        log::debug("invoke method={}", method);
        auto it = map_invokers_.find({method.data(), method.size()});
        if (it == map_invokers_.end())
        {
            return std::unexpected{make_rpc_error(RpcError::UnregisteredMethod)};
        }
        else
        {
            std::string parameters;
            std::string result;
            // FIXME: This getline might be fragile if parameters have newlines, but keeping Zedio logic
            std::getline(iss, parameters);
            it->second(parameters, result);
            return result;
        }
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
                // Important: handle_rpc must capture 'this' safely. 
                // Assuming RpcServer lives as long as the server runs.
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
            std::array<char, 1024> buf{};

            auto req = co_await rpc_framed.read_frame<RpcMessage>(buf);
            if (!req)
            {
                log::info("client closed or error: {}", req.error().message());
                break;
            }

            auto payload    = req.value().payload;
            auto has_result = this->invoke(payload);
            if (!has_result)
            {
                log::error("{}: {}", has_result.error().message(), payload);
                break;
            }
            RpcMessage resp{has_result.value()};

            auto res = co_await rpc_framed.write_frame<RpcMessage>(resp);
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
    std::unordered_map<std::string, std::function<void(std::string_view name, std::string& result)>>
        map_invokers_;
};

} // namespace coro::rpc
