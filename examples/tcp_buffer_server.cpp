#include "coro/coro.hpp"
#include "coro/io/net/buffer.hpp"

using namespace coro;

task<> session(int fd)
{
    io::net::buffer buf;
    auto conn = io::net::tcp::tcp_connector(fd);
    int ret = 0;
    
    while (true)
    {
        // 准备读取空间 (Prepare space for reading)
        auto write_span = buf.prepare(1024);
        
        // 读取数据 (Read data)
        ret = co_await conn.read(write_span.data(), write_span.size());
        
        if (ret <= 0) break;
        
        // 提交已读取的数据 (Commit read data)
        buf.commit(ret);
        
        log::info("client {} receive {} bytes: {}", fd, buf.size(), buf.data_string_view());
        
        // 将数据写回 (Write data back)
        // 注意：conn.write 需要 char*，所以我们使用非 const data()
        auto read_span = buf.data();
        int sent = co_await conn.write(read_span.data(), read_span.size());
        
        // 消耗已写入的数据 (Consume written data)
        if (sent > 0) {
            buf.consume(sent);
        }
    }

    ret = co_await conn.close();
    log::info("client {} close connect", fd);
    assert(ret == 0);
}

task<> server(int port)
{
    log::info("buffer server start in {}", port);
    auto server = io::net::tcp::tcp_server(port);
    int client_fd;
    while ((client_fd = co_await server.accept()) > 0)
    {
        log::info("server receive new connect");
        submit_to_scheduler(session(client_fd));
    }
}

int main(int argc, char const* argv[])
{
    scheduler::init();
    submit_to_scheduler(server(8001));
    scheduler::loop();
    return 0;
}

