#pragma once

#include <concepts>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>
#include <type_traits>

namespace coro::rpc::simple_pack
{

// ------ Concepts (类型约束) ------

template <typename T>
concept Arithmetic = std::is_arithmetic_v<T>;

template <typename T>
concept StringLike = std::convertible_to<T, std::string_view>;

template <typename T>
concept Container = requires(T t) {
    t.begin();
    t.end();
    t.size();
    typename T::value_type;
} && !StringLike<T>;

// ------ Buffer ------

using Buffer = std::vector<char>;

// ------ Serializer (序列化器) ------

class Serializer
{
public:
    Serializer(Buffer& buf) : buf_(buf) {}

    // 基础类型直接拷贝内存 (假设小端序一致)
    template <Arithmetic T>
    void serialize(const T& val)
    {
        const char* ptr = reinterpret_cast<const char*>(&val);
        buf_.insert(buf_.end(), ptr, ptr + sizeof(T));
    }

    // 字符串: [长度(4字节)][内容]
    void serialize(std::string_view sv)
    {
        uint32_t len = static_cast<uint32_t>(sv.size());
        serialize(len);
        buf_.insert(buf_.end(), sv.begin(), sv.end());
    }

    void serialize(const std::string& s) { serialize(std::string_view(s)); }
    void serialize(const char* s) { serialize(std::string_view(s)); }

    // 容器: [元素个数(4字节)][元素1][元素2]...
    template <Container T>
    void serialize(const T& c)
    {
        uint32_t size = static_cast<uint32_t>(c.size());
        serialize(size);
        for (const auto& item : c)
        {
            serialize(item);
        }
    }

    // Pair: [first][second]
    template <typename T1, typename T2>
    void serialize(const std::pair<T1, T2>& p)
    {
        serialize(p.first);
        serialize(p.second);
    }

    // Tuple: [elem1][elem2]...
    template <typename... Args>
    void serialize(const std::tuple<Args...>& t)
    {
        std::apply([this](const auto&... args) { ((this->serialize(args)), ...); }, t);
    }
    
    // 自定义类型: 调用其 .serialize() 方法
    template <typename T>
    requires requires(T t, Serializer& s) { t.serialize(s); }
    void serialize(const T& t)
    {
        const_cast<T&>(t).serialize(*this);
    }

private:
    Buffer& buf_;
};

// ------ Deserializer (反序列化器) ------

class Deserializer
{
public:
    Deserializer(std::string_view data) : data_(data), offset_(0) {}

    template <Arithmetic T>
    void deserialize(T& val)
    {
        check(sizeof(T));
        std::memcpy(&val, data_.data() + offset_, sizeof(T));
        offset_ += sizeof(T);
    }

    void deserialize(std::string& s)
    {
        uint32_t len;
        deserialize(len);
        check(len);
        s.assign(data_.data() + offset_, len);
        offset_ += len;
    }

    template <Container T>
    void deserialize(T& c)
    {
        uint32_t size;
        deserialize(size);
        c.resize(size);
        for (auto& item : c)
        {
            deserialize(item);
        }
    }

    template <typename T1, typename T2>
    void deserialize(std::pair<T1, T2>& p)
    {
        deserialize(p.first);
        deserialize(p.second);
    }

    template <typename... Args>
    void deserialize(std::tuple<Args...>& t)
    {
        std::apply([this](auto&... args) { ((this->deserialize(args)), ...); }, t);
    }

    template <typename T>
    requires requires(T t, Deserializer& d) { t.deserialize(d); }
    void deserialize(T& t)
    {
        t.deserialize(*this);
    }

private:
    void check(size_t len)
    {
        if (offset_ + len > data_.size())
            throw std::runtime_error("simple_pack: eof");
    }

    std::string_view data_;
    size_t           offset_;
};

// ------ Public API ------

template <typename... Args>
inline Buffer pack(const Args&... args)
{
    Buffer buf;
    Serializer s(buf);
    (s.serialize(args), ...);
    return buf;
}

template <typename T>
inline void unpack(std::string_view data, T& val)
{
    Deserializer d(data);
    d.deserialize(val);
}

} // namespace coro::rpc::simple_pack
