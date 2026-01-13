#pragma once

#include "coro/io/net/tcp/tcp.hpp"
#include "coro/log.hpp"
#include "coro/task.hpp"
#include "rpc_meta.pb.h" // CMake 会确保这个文件在 include path 中

// C
#include <cstdint>

// C++
#include <array>
#include <concepts>
#include <expected>
#include <span>
#include <string>
#include <string_view>

// Linux
#include <arpa/inet.h>
#include <netinet/in.h>

namespace coro::rpc
{

static constexpr size_t FIXED_LEN{4};

class RpcError
{
public:
    enum ErrorCode
    {
        InsufficientData = 9000,
        ConnectFailed,
        ReadEOF,
        ReadFailed,
        WriteFailed,
        ReadFrameFailed,
        WriteFrameFailed,
        UnregisteredMethod,
        PackError,
        RemoteError,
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

// Protobuf Codec
template <typename MessageType>
class RpcCodec
{
public:
    auto encode(const MessageType& message) -> std::string
    {
        std::string buf;
        
        // 1. Protobuf Serialize
        std::string payload;
        if (!message.SerializeToString(&payload)) {
            log::error("Protobuf serialize failed");
            return "";
        }

        // 2. Length Prefix (Network Byte Order)
        uint32_t length = static_cast<uint32_t>(payload.size());
        uint32_t net_len = htonl(length);
        
        buf.append(reinterpret_cast<const char*>(&net_len), 4);
        buf.append(payload);
        
        return buf;
    }
    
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

        // Protobuf Parse
        MessageType msg;
        if (!msg.ParseFromArray(buf.data() + FIXED_LEN, length)) {
             return std::unexpected{make_rpc_error(RpcError::ReadFrameFailed)};
        }

        return msg;
    }
};

template <typename Codec>
class Framed
{
public:
    explicit Framed(io::net::tcp::tcp_connector& stream) : stream_{stream} {}

public:
    template <typename FrameType>
    auto read_frame(std::span<char> buf) -> task<RpcResult<FrameType>>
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

            int ret = co_await stream_.read(remaining.data(), remaining.size());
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
            
            auto readed        = buf.subspan(0, nbytes);
            auto decode_result = codec_.decode(readed);
            if (!decode_result)
            {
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

    template <typename FrameType>
    auto write_frame(const FrameType& message) -> task<RpcResult<bool>>
    {
        auto encoded = codec_.encode(message);
        if (encoded.empty()) {
            co_return std::unexpected{make_rpc_error(RpcError::PackError)};
        }

        int ret = co_await stream_.write(encoded.data(), encoded.size());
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
