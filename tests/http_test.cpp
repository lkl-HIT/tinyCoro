#include "coro/coro.hpp"
#include "coro/io/net/http/http.hpp"
#include <gtest/gtest.h>
#include <thread>

using namespace coro;
using namespace coro::io::net::http;
using namespace std::chrono_literals;

// Simple handler for testing
task<http_response> echo_handler(const http_request& req)
{
    http_response resp;
    resp.set_status(http_status::OK);
    resp.set_body("Echo: " + req.url());
    co_return resp;
}

task<> http_test_server(int port)
{
    // Manually accept one connection for testing to avoid infinite loop
    io::net::tcp::tcp_server server(port);
    int fd = co_await server.accept();
    if (fd > 0)
    {
        auto conn = std::make_shared<http_connection>(fd, echo_handler);
        // Run with default timeout
        co_await conn->start();
    }
}

TEST(HttpTest, SimpleGet)
{
    scheduler::init();
    
    int port = 9001;
    
    // Start server
    submit_to_scheduler(http_test_server(port));
    
    // Client task
    auto client_job = [&]() -> task<> {
        // Wait for server to bind
        co_await coro::time::timer().set_by_duration(100ms);
        
        auto client = io::net::tcp::tcp_client("127.0.0.1", port);
        int ret = co_await client.connect();
        EXPECT_GT(ret, 0);
        
        if (ret > 0) {
            auto conn = io::net::tcp::tcp_connector(ret);
            
            // Send valid HTTP request
            std::string req_str = "GET /test_url HTTP/1.1\r\nHost: localhost\r\n\r\n";
            co_await conn.write(const_cast<char*>(req_str.data()), req_str.size());
            
            char buf[1024];
            std::error_code ec;
            // Read response
            int n = co_await conn.read(buf, sizeof(buf), 2s, ec);
            
            EXPECT_FALSE(ec);
            EXPECT_GT(n, 0);
            
            if (n > 0) {
                std::string resp(buf, n);
                // Verify response
                EXPECT_NE(resp.find("200 OK"), std::string::npos);
                EXPECT_NE(resp.find("Echo: /test_url"), std::string::npos);
            }
            
            co_await conn.close();
        }
    };
    
    submit_to_scheduler(client_job());
    
    scheduler::loop();
}

TEST(HttpTest, TimeoutTest)
{
    scheduler::init();
    
    int port = 9002;
    
    // Server that expects timeout
    auto server_job = [&]() -> task<> {
        io::net::tcp::tcp_server server(port);
        int fd = co_await server.accept();
        if (fd > 0)
        {
            auto conn = std::make_shared<http_connection>(fd, echo_handler);
            // Short timeout 500ms
            co_await conn->start(500ms);
        }
    };
    
    submit_to_scheduler(server_job());
    
    auto client_job = [&]() -> task<> {
        co_await coro::time::timer().set_by_duration(100ms);
        
        auto client = io::net::tcp::tcp_client("127.0.0.1", port);
        int ret = co_await client.connect();
        EXPECT_GT(ret, 0);
        
        if (ret > 0) {
            // Wait longer than server timeout (500ms) without sending anything
            co_await coro::time::timer().set_by_duration(1s);
            
            auto conn = io::net::tcp::tcp_connector(ret);
            char buf[10];
            std::error_code ec;
            // Server should have closed connection
            // We need a timeout here too otherwise we hang if server didn't close
            int n = co_await conn.read(buf, sizeof(buf), 2s, ec);
            
            // Either EOF (0) or Connection Reset/Aborted depending on platform timing
            if (ec) {
                // If error, it's fine as long as connection is broken
            } else {
                EXPECT_EQ(n, 0);
            }
            
            co_await conn.close();
        }
    };
    
    submit_to_scheduler(client_job());
    
    scheduler::loop();
}

int main(int argc, char **argv) {
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
