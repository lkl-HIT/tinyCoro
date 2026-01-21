#pragma once

#include "coro/io/net/tcp/tcp.hpp"
#include "coro/log.hpp"
#include "coro/task.hpp"
#include "rpc_meta.pb.h"

// C
#include <cstdint>

// C++
#include <array>
#include <concepts>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <chrono>

// Linux
#include <arpa/inet.h>
#include <netinet/in.h>

namespace coro::rpc
{

// RPC 协议头部长度 (4字节表示包体长度)
static constexpr size_t FIXED_LEN{4};

/**
 * @brief RPC 错误码定义
 */
class RpcError
{
public:
    enum ErrorCode
    {
        InsufficientData = 9000, ///< 数据不足，需要继续读取
        ConnectFailed,           ///< 连接失败
        ReadEOF,                 ///< 对端关闭连接
        ReadFailed,              ///< 读取错误
        WriteFailed,             ///< 写入错误
        ReadFrameFailed,         ///< 读取数据帧失败
        WriteFrameFailed,        ///< 写入数据帧失败
        UnregisteredMethod,      ///< 调用的方法未注册
        PackError,               ///< 序列化/反序列化错误
        RemoteError,             ///< 远程执行错误
        Timeout,                 ///< 操作超时
    };

public:
    explicit RpcError(int err_code) : err_code_{err_code} {}

public:
    [[nodiscard]] auto value() const noexcept -> int { return err_code_; }

    [[nodiscard]] auto message() const noexcept -> std::string_view
    {
        switch (err_code_)
        {
        case InsufficientData:
            return "Insufficient data";
        case ConnectFailed:
            return "Connect failed";
        case ReadEOF:
            return "Read eof";
        case ReadFailed:
            return "Read failed";
        case WriteFailed:
            return "Write failed";
        case ReadFrameFailed:
            return "Read frame failed";
        case WriteFrameFailed:
            return "Write frame failed";
        case UnregisteredMethod:
            return "Unregistered method";
        case PackError:
            return "Serialization error";
        case RemoteError:
            return "Remote execution error";
        case Timeout:
            return "Operation timeout";
        default:
            return "Unknown error";
        }
    }

private:
    int err_code_;
};

[[nodiscard]] static inline auto make_rpc_error(int err) -> RpcError
{
    return RpcError{err};
}

template <typename T>
using RpcResult = std::expected<T, RpcError>;

/**
 * @brief RPC 编解码器
 * 负责将 RpcPacket 序列化为二进制流，以及从二进制流反序列化为 RpcPacket。
 * 使用 Protobuf 进行序列化。
 * 协议格式: [Length (4 bytes, Big Endian)][Protobuf Payload]
 * 
 * @tparam MessageType 通常为 RpcPacket
 */
template <typename MessageType>
class RpcCodec
{
public:
    /**
     * @brief 编码消息
     * @param message Protobuf 消息对象
     * @return 包含长度前缀和序列化数据的字符串
     */
    auto encode(const MessageType& message) -> std::string
    {
        std::string buf;
        
        // 1. Protobuf 序列化
        std::string payload;
        if (!message.SerializeToString(&payload)) {
            log::error("Protobuf serialize failed");
            return "";
        }

        // 2. 添加长度前缀 (网络字节序)
        uint32_t length = static_cast<uint32_t>(payload.size());
        uint32_t net_len = htonl(length);
        
        buf.append(reinterpret_cast<const char*>(&net_len), 4);
        buf.append(payload);
        
        return buf;
    }
    
    /**
     * @brief 解码消息
     * @param buf 输入缓冲区
     * @return 解码后的消息对象，或错误码
     */
    auto decode(std::span<char> buf) -> RpcResult<MessageType>
    {
        if (buf.size() < FIXED_LEN)
        {
            return std::unexpected{make_rpc_error(RpcError::InsufficientData)};
        }
        
        // 读取长度
        uint32_t net_len = 0;
        std::memcpy(&net_len, buf.data(), 4);
        uint32_t length = ntohl(net_len);

        if (buf.size() - FIXED_LEN < length)
        {
            return std::unexpected{make_rpc_error(RpcError::InsufficientData)};
        }

        // Protobuf 反序列化
        MessageType msg;
        if (!msg.ParseFromArray(buf.data() + FIXED_LEN, length)) {
             return std::unexpected{make_rpc_error(RpcError::ReadFrameFailed)};
        }

        return msg;
    }
};

/**
 * @brief 分帧处理器
 * 处理 TCP 流式数据的粘包/拆包问题。
 * 
 * @tparam Codec 编解码器类型
 */
template <typename Codec>
class Framed
{
public:
    explicit Framed(io::net::tcp::tcp_connector& stream) : stream_{stream} {}

public:
    /**
     * @brief 读取一个完整的数据帧
     * @tparam FrameType 帧类型
     * @param buf 读取缓冲区
     * @param timeout 超时时间 (0 表示无限等待)
     * @return 成功返回帧对象，失败返回错误
     */
    template <typename FrameType>
    auto read_frame(std::span<char> buf, std::chrono::nanoseconds timeout = std::chrono::seconds(0)) -> task<RpcResult<FrameType>>
    {
        std::size_t nbytes = 0;
        while (true)
        {
            auto remaining = buf.subspan(nbytes);
            if (remaining.empty())
            {
                 log::error("Buffer full in read_frame");
                 co_return std::unexpected{make_rpc_error(RpcError::ReadFailed)};
            }

            int ret = 0;
            if (timeout.count() > 0) {
                // 带超时的读取
                std::error_code ec;
                ret = co_await stream_.read(remaining.data(), remaining.size(), timeout, ec);
                if (ec) {
                    if (ec == std::errc::timed_out) {
                        co_return std::unexpected{make_rpc_error(RpcError::Timeout)};
                    }
                    co_return std::unexpected{make_rpc_error(RpcError::ReadFailed)};
                }
            } else {
                // 普通读取
                ret = co_await stream_.read(remaining.data(), remaining.size());
            }

            if (ret < 0)
            {
                log::error("Read failed with error: {}", ret);
                co_return std::unexpected{make_rpc_error(RpcError::ReadFailed)};
            }
            if (ret == 0)
            {
                co_return std::unexpected{make_rpc_error(RpcError::ReadEOF)};
            }
            nbytes += ret;
            
            // 尝试解码
            auto readed        = buf.subspan(0, nbytes);
            auto decode_result = codec_.decode(readed);
            if (!decode_result)
            {
                // 如果数据不足，继续读取；否则报错
                if (decode_result.error().value() == RpcError::InsufficientData)
                {
                    continue;
                }
                else
                {
                    log::error("{}", decode_result.error().message());
                    break;
                }
            }
            co_return decode_result;
        }
        co_return std::unexpected{make_rpc_error(RpcError::ReadFrameFailed)};
    }

    /**
     * @brief 写入一个完整的数据帧
     * @tparam FrameType 帧类型
     * @param message 消息对象
     * @param timeout 超时时间
     * @return 成功返回 true，失败返回错误
     */
    template <typename FrameType>
    auto write_frame(const FrameType& message, std::chrono::nanoseconds timeout = std::chrono::seconds(0)) -> task<RpcResult<bool>>
    {
        auto encoded = codec_.encode(message);
        if (encoded.empty()) {
            co_return std::unexpected{make_rpc_error(RpcError::PackError)};
        }

        int ret = 0;
        if (timeout.count() > 0) {
            std::error_code ec;
            ret = co_await stream_.write(encoded.data(), encoded.size(), timeout, ec);
            if (ec) {
                if (ec == std::errc::timed_out) {
                    co_return std::unexpected{make_rpc_error(RpcError::Timeout)};
                }
                co_return std::unexpected{make_rpc_error(RpcError::WriteFailed)};
            }
        } else {
            ret = co_await stream_.write(encoded.data(), encoded.size());
        }

        if (ret <= 0)
        {
            log::error("Write failed with error: {}", ret);
            co_return std::unexpected{make_rpc_error(RpcError::WriteFailed)};
        }
        co_return true;
    }

private:
    Codec                        codec_;
    io::net::tcp::tcp_connector& stream_;
};

using RpcFramed = Framed<RpcCodec<RpcPacket>>;

} // namespace coro::rpc
