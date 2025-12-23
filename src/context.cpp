#include "coro/context.hpp"
#include "coro/scheduler.hpp"

namespace coro
{
context::context() noexcept
{
    m_id = ginfo.context_id.fetch_add(1, std::memory_order_relaxed);
}

context::~context() noexcept
{
    if(m_job)
        m_job->request_stop();
    
        m_engine.wake_up();
}

auto context::start() noexcept -> void
{
    m_job = make_unique<jthread>(
        [this](stop_token token)
        {
            this->init();

            // Stop cb is empty means this context is out control of scheduler,
            // so it should learn to close itself
            if (!(this->m_stop_cb))
            {
                m_stop_cb = [&]() { m_job->request_stop(); };
            }
            this->run(token);
            this->deinit();
        });
}

auto context::notify_stop() noexcept -> void
{
    m_job->request_stop();
    m_engine.wake_up();
}

auto context::set_stop_cb(stop_cb cb) noexcept -> void
{
    m_stop_cb = cb;
}

auto context::init() noexcept -> void
{
    linfo.ctx = this;
    m_engine.init();
}

auto context::deinit() noexcept -> void
{
    linfo.ctx = nullptr;
    m_engine.deinit();
}

auto context::run(stop_token token) noexcept -> void
{
    while (!token.stop_requested())
    {
        process_work();
        // if (token.stop_requested() && empty_wait_task())
        // {
        //     if (!m_engine.ready())
        //     {
        //         break;
        //     }
        //     else
        //     {
        //         continue;
        //     }
        // }
        if (empty_wait_task())//没有IO事件，也没有因为同步组件阻塞的协程任务
        {
            if (!m_engine.ready())//也没有要做的任务了
            {
                m_stop_cb();//工作线程停止回调
            }
            else
            {
                continue;
            }
        }

        poll_work();//处理IO任务，会阻塞等待（休息）
        // if (token.stop_requested() && empty_wait_task() && !m_engine.ready())
        // {
        //     break;
        // }
    }
}

auto context::process_work() noexcept -> void
{
    // Why don't use below codes?--快照式，防止IO事件饿死
    // while (m_engine.ready())
    // {
    //     m_engine.exec_one_task();
    // }
    // I want to keep task processed in a fifo order,
    // even task queue was added more tasks during process_work,
    // just process io task next

    auto num = m_engine.num_task_schedule();
    for (int i = 0; i < num; i++)
    {
        m_engine.exec_one_task();
    }
}

}; // namespace coro