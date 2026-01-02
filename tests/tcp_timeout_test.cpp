#include "coro/coro.hpp"
#include <gtest/gtest.h>
#include <chrono>
#include <iostream>

using namespace coro;
using namespace std::chrono_literals;

// Helper server: accepts a connection, waits for delay, then sends data
task<> timeout_test_server(int port, std::chrono::milliseconds delay)
{
    try {
        auto server = io::net::tcp::tcp_server(port);
        int client_fd = co_await server.accept();
        if (client_fd <= 0) co_return;

        // Simulate processing delay
        if (delay.count() > 0) {
            co_await coro::time::timer().set_by_duration(delay);
        }

        auto conn = io::net::tcp::tcp_connector(client_fd);
        char msg[] = "hello";
        co_await conn.write(msg, sizeof(msg));
        co_await conn.close();
    } catch (...) {
        // ignore errors in server background task
    }
}

TEST(TcpTimeoutTest, ReadTimeoutTriggers) {
    scheduler::init();

    int port = 8002;
    bool timeout_detected = false;
    bool connect_success = false;

    // Server task
    submit_to_scheduler(timeout_test_server(port, 500ms));

    // Client task
    auto client_job = [&]() -> task<> {
        // Wait briefly to ensure server binds port
        co_await coro::time::timer().set_by_duration(50ms);

        auto client = io::net::tcp::tcp_client("127.0.0.1", port);
        int ret = co_await client.connect();
        
        if (ret > 0) {
            connect_success = true;
            auto conn = io::net::tcp::tcp_connector(ret);
            char buf[128];
            std::error_code ec;

            // Use regular read with timeout
            int n = co_await conn.read(buf, sizeof(buf), 100ms, ec);

            if (ec == std::errc::timed_out) {
                timeout_detected = true;
            } else {
                std::cout << "Unexpected: read returned " << n << ", ec=" << ec.message() << std::endl;
            }
            
            co_await conn.close();
        } else {
            std::cout << "Connect failed: " << ret << std::endl;
        }
    };

    submit_to_scheduler(client_job());

    scheduler::loop();

    EXPECT_TRUE(connect_success) << "Client failed to connect";
    EXPECT_TRUE(timeout_detected) << "Read should have timed out";
}

TEST(TcpTimeoutTest, ReadSuccessBeforeTimeout) {
    scheduler::init();
    
    int port = 8003;
    bool success = false;
    bool timeout_detected = false;

    // Server replies immediately (0 delay)
    submit_to_scheduler(timeout_test_server(port, 0ms));

    auto client_job = [&]() -> task<> {
        co_await coro::time::timer().set_by_duration(50ms);

        auto client = io::net::tcp::tcp_client("127.0.0.1", port);
        int ret = co_await client.connect();
        
        if (ret > 0) {
            auto conn = io::net::tcp::tcp_connector(ret);
            char buf[128];
            std::error_code ec;
            
            // Timeout 500ms > server delay 0ms
            int n = co_await conn.read(buf, sizeof(buf), 500ms, ec);

            if (!ec) {
                success = true;
            } else if (ec == std::errc::timed_out) {
                timeout_detected = true;
            }
            
            co_await conn.close();
        }
    };

    submit_to_scheduler(client_job());

    scheduler::loop();

    EXPECT_TRUE(success) << "Read should have succeeded";
    EXPECT_FALSE(timeout_detected) << "Read timed out unexpectedly";
}

int main(int argc, char **argv) {
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
