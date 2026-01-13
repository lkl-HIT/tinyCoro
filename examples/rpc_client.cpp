#include "coro/coro.hpp"
#include "coro/rpc/rpc_client.hpp"
#include "rpc_person.hpp"

using namespace coro;
using namespace coro::rpc;

task<> client_main()
{
    auto connect_res = co_await RpcClient::connect("127.0.0.1", 9000);
    if (!connect_res)
    {
        log::error("Connect failed: {}", connect_res.error().message());
        co_return;
    }

    auto client = std::move(connect_res.value());

    auto person_res = co_await client.call<Person>("get_person");
    if (person_res)
    {
        auto person = person_res.value();
        log::info("get_person name={}, age={}", person.name, person.age);
    }
    else
    {
        log::error("get_person failed: {}", person_res.error().message());
    }

    auto add_res = co_await client.call<int>("add", 1, 2);
    if (add_res)
    {
        log::info("add(1, 2) result={}", add_res.value());
    }
    else
    {
        log::error("add failed: {}", add_res.error().message());
    }

    auto mul_res = co_await client.call<double>("mul", 64.0, 64.0);
    if (mul_res)
    {
        log::info("mul(64, 64) result={}", mul_res.value());
    }
    else
    {
        log::error("mul failed: {}", mul_res.error().message());
    }
    
    co_await client.close();
}

int main(int argc, char const* argv[])
{
    scheduler::init();
    scheduler::submit(client_main());
    scheduler::loop();
    return 0;
}
