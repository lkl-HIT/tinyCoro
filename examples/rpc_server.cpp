#include "coro/coro.hpp"
#include "coro/rpc/rpc_server.hpp"
#include "rpc_person.hpp"

using namespace coro;
using namespace coro::rpc;

auto add(int a, int b) -> int
{
    return a + b;
}

auto mul(double a, double b) -> double
{
    return a * b;
}

auto get_person() -> Person
{
    return {"zhangsan", 18};
}

task<> server_main()
{
    RpcServer server(9000);
    server.register_handler("add", add);
    server.register_handler("mul", mul);
    server.register_handler("get_person", get_person);

    co_await server.run();
}

int main(int argc, char const* argv[])
{
    scheduler::init();
    scheduler::submit(server_main());
    scheduler::loop();
    return 0;
}
