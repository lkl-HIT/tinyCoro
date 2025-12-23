#include "coro/comp/mutex.hpp"
#include "coro/scheduler.hpp"

namespace coro
{
//协程唤醒接口
auto mutex::mutex_awaiter::await_resume() noexcept -> void
{
    m_ctx.unregister_wait();
}

auto mutex::mutex_awaiter::await_suspend(std::coroutine_handle<> handle) noexcept -> bool
{
    m_await_coro = handle;//保存好协程上下文
    m_ctx.register_wait();//协程生命周期管理
    return register_lock();//锁状态决定是否挂起
}

//基于状态机的循环-基于锁状态的cas循环
auto mutex::mutex_awaiter::register_lock() noexcept -> bool
{
    while (true)
    {
        auto state = m_mtx.m_state.load(std::memory_order_acquire);//判断锁的状态
        m_next     = nullptr;
        if (state == mutex::nolocked)
        {
            if (m_mtx.m_state.compare_exchange_weak(
                    state, mutex::locked_no_waiting, std::memory_order_acq_rel, std::memory_order_relaxed))//成功路径和失败路径内存序-放宽失败内存序
            {
                return false;//同时实现判断锁和尝试抢锁-枪锁cas
            }
        }
        else
        {
            m_next = reinterpret_cast<mutex_awaiter*>(state);
            if (m_mtx.m_state.compare_exchange_weak(
                    state, reinterpret_cast<awaiter_ptr>(this), std::memory_order_acq_rel, std::memory_order_relaxed))//-挂载awaiter cas
            {
                // m_ctx.register_wait(m_register_state);
                // m_register_state = false;
                return true;
            }
        }
    }
}

//恢复协程工作
auto mutex::mutex_awaiter::resume() noexcept -> void
{
    m_ctx.submit_task(m_await_coro);
    // m_ctx.unregister_wait();
    // m_register_state = true;
}

auto mutex::try_lock() noexcept -> bool
{
    auto target = nolocked;
    return m_state.compare_exchange_strong(target, locked_no_waiting, std::memory_order_acq_rel, memory_order_relaxed);//同时实现判断和抢锁
}//strong保证不存在虚假失败，一般用在不需要循环的时候

auto mutex::lock() noexcept -> mutex_awaiter
{
    return mutex_awaiter(local_context(), *this);
}

auto mutex::unlock() noexcept -> void
{
    assert(m_state.load(std::memory_order_acquire) != nolocked && "unlock the mutex with unlock state");

    auto to_resume = reinterpret_cast<mutex_awaiter*>(m_resume_list_head);
    if (to_resume == nullptr) //当等待唤醒列表为空时-通过无锁栈判断是可以真的unlock了还是从队列唤醒
    {
        auto target = locked_no_waiting;
        if (m_state.compare_exchange_strong(target, nolocked, std::memory_order_acq_rel, std::memory_order_relaxed))
        {
            return;
        }

        auto head = m_state.exchange(locked_no_waiting, std::memory_order_acq_rel);
        assert(head != nolocked && head != locked_no_waiting);

        auto awaiter = reinterpret_cast<mutex_awaiter*>(head);//批量从原子栈中取出链表并反转-缓存，分解挂起和唤醒，同时转换无锁栈到无锁队列，减少高并发下的cas操作
        do
        {
            auto temp       = awaiter->m_next;
            awaiter->m_next = to_resume;
            to_resume       = awaiter;
            awaiter         = temp;
        } while (awaiter != nullptr);
    }

    assert(to_resume != nullptr && "unexpected to_resume value: nullptr");
    m_resume_list_head = to_resume->m_next;
    to_resume->resume();
}

auto mutex::lock_guard() noexcept -> mutex_guard_awaiter
{
    return mutex_guard_awaiter(local_context(), *this);
}
}; // namespace coro