#pragma once

#include <span>
#include <vector>
#include <cstddef>
#include <cstring>
#include <string_view>
#include <algorithm>

namespace coro::io::net
{

class buffer
{
public:
    inline static constexpr std::size_t kDefaultDelta = 128;

    buffer(std::size_t initial_size = kDefaultDelta)
        : m_buffer(initial_size)
        , m_get_idx(0)
        , m_put_idx(0)
    {
    }

    // readable size
    [[nodiscard]]
    std::size_t size() const noexcept
    {
        return m_put_idx - m_get_idx;
    }

    [[nodiscard]]
    std::size_t capacity() const noexcept
    {
        return m_buffer.size();
    }
    
    // Get readable data as span of chars
    [[nodiscard]]
    std::span<char> data() noexcept
    {
        return std::span<char>{m_buffer.data() + m_get_idx, size()};
    }

    [[nodiscard]]
    std::span<const char> data() const noexcept
    {
        return std::span<const char>{m_buffer.data() + m_get_idx, size()};
    }

    [[nodiscard]]
    char* data_ptr() noexcept 
    {
        return m_buffer.data() + m_get_idx;
    }

    [[nodiscard]]
    const char* data_ptr() const noexcept 
    {
        return m_buffer.data() + m_get_idx;
    }

    [[nodiscard]]
    std::string_view data_string_view() const noexcept
    {
        return std::string_view{m_buffer.data() + m_get_idx, size()};
    }

    // Prepare space for writing n bytes
    [[nodiscard]]
    std::span<char> prepare(std::size_t n)
    {
        reserve(n);
        return std::span<char>{m_buffer.data() + m_put_idx, n};
    }

    // Confirm n bytes written
    void commit(std::size_t n) noexcept
    {
        n = std::min<std::size_t>(n, m_buffer.size() - m_put_idx);
        m_put_idx += n;
    }

    // Consume n bytes (mark as read)
    void consume(std::size_t n)
    {
        if (m_get_idx + n >= m_put_idx)
        {
            m_get_idx = 0;
            m_put_idx = 0;
            return;
        }
        m_get_idx += n;
    }
    
    void reset() {
        m_get_idx = 0;
        m_put_idx = 0;
    }

protected:
    void reserve(std::size_t n)
    {
        if (available_capacity() >= n)
        {
            return;
        }
        
        // If there is space at the beginning, move data to front
        if (m_get_idx > 0)
        {
            std::size_t readable = size();
            if (readable > 0) {
                std::memmove(m_buffer.data(), m_buffer.data() + m_get_idx, readable);
            }
            m_get_idx = 0;
            m_put_idx = readable;
        }

        // Check again if space is sufficient
        if (available_capacity() >= n)
        {
            return;
        }

        // Resize if necessary
        std::size_t new_size = std::max(m_buffer.size() + n, m_buffer.size() * 2);
        m_buffer.resize(new_size);
    }
    
    std::size_t available_capacity() const {
        return m_buffer.size() - m_put_idx;
    }

private:
    std::vector<char> m_buffer;
    std::size_t m_get_idx;
    std::size_t m_put_idx;
};

} // namespace coro::io::net
