#include "coro/comp/condition_variable.hpp"
#include "coro/scheduler.hpp"

namespace coro
{
auto condition_variable::cv_awaiter::await_suspend(std::coroutine_handle<> handle) noexcept -> bool
{
    m_await_coro = handle;
    return register_lock();
}

auto condition_variable::cv_awaiter::await_resume() noexcept -> void
{
    m_ctx.unregister_wait(m_suspend_state);//可能会多次或不阻塞，因此引入状态量来控制引用计数
}

auto condition_variable::cv_awaiter::register_lock() noexcept -> bool
{
    if (m_cond && m_cond())
    {
        return false;//谓词判断成功，直接返回，不需要解锁
    }

    m_ctx.register_wait(!m_suspend_state);//可能会多次阻塞，因此引入状态量来控制引用计数
    m_suspend_state = true;

    register_cv();//由条件变量掌管awaiter
    m_mtx.unlock();//解锁并陷入阻塞
    return true;
}

auto condition_variable::cv_awaiter::register_cv() noexcept -> void
{
    m_next = nullptr;

    m_cv.m_lock.lock();//使用自旋锁维护无锁队列？-在临界区比较短，线程/协程切换开销更大，无锁又太复杂的时候用自旋锁比较好
    if (m_cv.m_tail == nullptr)
    {
        m_cv.m_head = m_cv.m_tail = this;
    }
    else
    {
        m_cv.m_tail->m_next = this;
        m_cv.m_tail         = this;
    }
    m_cv.m_lock.unlock();
}

auto condition_variable::cv_awaiter::wake_up() noexcept -> void
{
    if (!mutex_awaiter::register_lock())//尝试拿锁
    {
        resume();//尝试恢复
    }
}

auto condition_variable::cv_awaiter::resume() noexcept -> void
{
    if (m_cond && !m_cond())//谓词条件不满足
    {
        m_ctx.register_wait(!m_suspend_state);
        m_suspend_state = true;

        register_cv();
        m_mtx.unlock();
        return;
    }
    mutex_awaiter::resume();//满足则调用底层恢复协程
}

condition_variable::~condition_variable() noexcept
{
    assert(m_head == nullptr && m_tail == nullptr && "exist sleep awaiter when cv destruct");
}

auto condition_variable::wait(mutex& mtx) noexcept -> cv_awaiter
{
    return cv_awaiter(local_context(), mtx, *this);
}

auto condition_variable::wait(mutex& mtx, cond_type&& cond) noexcept -> cv_awaiter
{
    return cv_awaiter(local_context(), mtx, *this, cond);
}

auto condition_variable::wait(mutex& mtx, cond_type& cond) noexcept -> cv_awaiter
{
    return cv_awaiter(local_context(), mtx, *this, cond);
}

// https://stackoverflow.com/questions/17101922/do-i-have-to-acquire-lock-before-calling-condition-variable-notify-one
auto condition_variable::notify_one() noexcept -> void
{
    m_lock.lock();
    auto cur = m_head;
    if (cur != nullptr)
    {
        m_head = reinterpret_cast<cv_awaiter*>(m_head->m_next);
        if (m_head == nullptr)
        {
            m_tail = nullptr;
        }
        m_lock.unlock();
        cur->wake_up();
    }
    else
    {
        m_lock.unlock();
    }
}

auto condition_variable::notify_all() noexcept -> void
{
    cv_awaiter* nxt{nullptr};

    m_lock.lock();
    auto cur_head = m_head;
    m_head = m_tail = nullptr;
    m_lock.unlock();//缩小临界区

    while (cur_head != nullptr)
    {
        nxt = reinterpret_cast<cv_awaiter*>(cur_head->m_next);
        cur_head->wake_up();
        cur_head = nxt;
    }
}
} // namespace coro
