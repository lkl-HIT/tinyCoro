#pragma once

#include <coroutine>
#include <system_error>
#include <cerrno>

#include "coro/context.hpp"
#include "coro/io/io_info.hpp"
#include "coro/uring_proxy.hpp"

namespace coro::io::detail
{

class base_io_awaiter
{
public:
    void set_error_ptr(std::error_code* ec) noexcept { m_error_ptr = ec; }

    base_io_awaiter() noexcept : m_urs(coro::detail::local_engine().get_free_urs())
    {
        // TODO: you should no-block wait when get_free_urs return nullptr,
        // this means io submit rate is too high.
        assert(m_urs != nullptr && "io submit rate is too high");
    }

    constexpr auto await_ready() noexcept -> bool { return false; }

    auto await_suspend(std::coroutine_handle<> handle) noexcept -> void { m_info.handle = handle; }

    auto await_resume() noexcept -> int32_t
    {
        if (m_error_ptr)
        {
            if (m_info.result < 0)
            {
                if (m_info.result == -ECANCELED)
                {
                    *m_error_ptr = std::make_error_code(std::errc::timed_out);
                }
                else
                {
                    *m_error_ptr = std::error_code(-m_info.result, std::generic_category());
                }
            }
            else
            {
                m_error_ptr->clear();
            }
        }
        return m_info.result;
    }

protected:
    io_info             m_info;
    coro::uring::ursptr m_urs;
    std::error_code*    m_error_ptr{nullptr};
};

}; // namespace coro::io::detail