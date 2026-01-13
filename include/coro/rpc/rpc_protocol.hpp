#pragma once

#include "coro/io/net/tcp/tcp.hpp"
#include "coro/log.hpp"
#include "coro/task.hpp"

// C
#include <cstdint>

// C++
#include <array>
#include <concepts>
#include <expected>
#include <span>
#include <sstream>
#include <string>
#include <string_view>

// Linux
#include <arpa/inet.h>
#include <netinet/in.h>

namespace coro::rpc
{

static constexpr size_t FIXED_LEN{4};

inline auto read_u32(std::span<char> bytes) -> uint32_t
{
    uint32_t value = 0;
    value |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[0])) << 24;
    value |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[1])) << 16;
    value |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[2])) << 8;
    value |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[3]));
    return value;
}

inline void write_u32(uint32_t value, std::span<uint8_t> bytes)
{
    bytes[0] = static_cast<uint8_t>((value >> 24) & 0xFF);
    bytes[1] = static_cast<uint8_t>((value >> 16) & 0xFF);
    bytes[2] = static_cast<uint8_t>((value >> 8) & 0xFF);
    bytes[3] = static_cast<uint8_t>(value & 0xFF);
}

template <typename T>
    requires requires(std::string_view buf) {
        {
            T::deserialize(buf)
        } -> std::convertible_to<T>;
    }
static auto deserialize(std::string_view data) -> T
{
    return T::deserialize({data.data(), data.size()});
}

template <typename T>
    requires std::is_fundamental_v<T>
static auto deserialize(std::string_view data) -> T
{
    std::istringstream iss({data.begin(), data.size()});

    T t;
    iss >> t;
    return t;
}

template <typename T>
    requires requires(T t) {
        {
            t.serialize()
        } -> std::convertible_to<std::string_view>;
    }
static auto serialize(T t) -> std::string
{
    return t.serialize();
}

template <typename T>
    requires std::is_fundamental_v<T>
static auto serialize(T t) -> std::string
{
    std::ostringstream oss;
    oss << t;
    return oss.str();
}

struct RpcMessage
{
    std::string payload; // Use string instead of string_view to own data

    void write_to(std::string& buf) const
    {
        std::array<unsigned char, 4> bytes{};
        uint32_t                     length = payload.size();

        write_u32(length, bytes);
        buf.append(std::string_view{reinterpret_cast<char*>(bytes.data()), bytes.size()});
        buf.append(payload);
    }
};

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
        default:
            return "Unknown error";
        }
    }

private:
    int err_code_;
};

[[nodiscard]] static inline auto make_rpc_error(int err) -> RpcError
{
    assert(err >= 9000);
    return RpcError{err};
}

template <typename T>
using RpcResult = std::expected<T, RpcError>;

template <typename MessageType>
class RpcCodec
{
public:
    auto encode(MessageType& message) -> std::string
    {
        std::string buf;
        message.write_to(buf);
        return buf;
    }
    auto decode(std::span<char> buf) -> RpcResult<MessageType>
    {
        if (buf.size() < FIXED_LEN)
        {
            return std::unexpected{make_rpc_error(RpcError::InsufficientData)};
        }
        auto length = read_u32(buf);
        if (buf.size() - FIXED_LEN < length)
        {
            return std::unexpected{make_rpc_error(RpcError::InsufficientData)};
        }

        return MessageType{std::string{buf.begin() + FIXED_LEN, buf.begin() + FIXED_LEN + length}};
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
                 // Buffer full but not enough for a frame? 
                 // Simple implementation assumes buf is large enough for at least one frame
                 // or that codec handles partials. 
                 // But here we rely on codec returning InsufficientData until we have enough.
                 // If buffer is full, we can't read more.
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
            // Decode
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
        requires requires(FrameType msg, std::string& buf) { msg.write_to(buf); }
    auto write_frame(FrameType& message) -> task<RpcResult<bool>>
    {
        auto encoded = codec_.encode(message);

        int ret = co_await stream_.write(encoded.data(), encoded.size());
        if (ret <= 0)
        {
            log::error("Write failed with error: {}", ret);
            co_return std::unexpected{make_rpc_error(RpcError::WriteFailed)};
        }
        co_return true;
    }

private:
    Codec                    codec_;
    io::net::tcp::tcp_connector& stream_;
};

using RpcFramed = Framed<RpcCodec<RpcMessage>>;

} // namespace coro::rpc
