#pragma once

#include <exception>
#include <variant> //类型安全的联合体，知道当前存的是什么类型。切换类型时，自动调用旧值的析构函数，新值的构造函数。
                   //数据直接存放在栈上（和 union 一样），没有任何额外的堆分配。

#include "coro/concepts/common.hpp"

namespace coro::detail
{
/**
 * @brief 协程返回值容器
 * 用于存储协程执行的结果（正常返回值或异常），并处理返回值的生命周期
 *
 * @tparam T 协程的返回值类型
 */
template<typename T>
// requires(!std::same_as<T, void> && !concepts::pod_type<T>)
struct container
{
private:
    /**
     * @brief 标记返回值未设置的状态
     * 作为一个空的占位符类型，用于 variant 的第一个选项
     */
    struct unset_return_value
    {
        unset_return_value() {}
        unset_return_value(unset_return_value&&)      = delete;
        unset_return_value(const unset_return_value&) = delete;
        auto operator=(unset_return_value&&)          = delete;
        auto operator=(const unset_return_value&)     = delete;
    };

public:
    // 判断 T 是否为引用类型，constexpr天然是常量，代表编译器构建出来，程序运行时直接使用结果，不需要消耗 CPU 周期。const是常量，constexpr是常量表达式。constexpr修饰函数不一定编译器出现结果
    static constexpr bool return_type_is_reference = std::is_reference_v<T>;

    // 实际存储类型：相当于是编译期间的三元运算符
    // 如果 T 是引用，存储其指针 (T*)
    // 如果 T 是对象，存储去除了 const 的类型
    using stored_type =
        std::conditional_t<return_type_is_reference, std::remove_reference_t<T>*, std::remove_const_t<T>>;//variant不能存储const类型和引用类型，为什么返回类型是引用的话要改为指针

    // 使用 std::variant 存储三种可能的状态：
    // 1. unset_return_value: 初始状态，未设置
    // 2. stored_type: 正常返回值
    // 3. std::exception_ptr: 协程抛出的异常
    using variant_type = std::variant<unset_return_value, stored_type, std::exception_ptr>;//类型安全联合体存储，为什么要空类型呢？-节省内存，自动管理生命周期，类型安全，像 std::optional没有“空”的概念

    /**
     * @brief 设置返回值 (co_return 触发)
     * @tparam value_type 输入值的类型
     * @param value 要返回的值
     */
    template<typename value_type>
        requires(return_type_is_reference and std::is_constructible_v<T, value_type &&>) or
                (not return_type_is_reference and std::is_constructible_v<stored_type, value_type &&>)//requires子句，c++20，保证能构造
    auto return_value(value_type&& value) -> void
    {
        if constexpr (return_type_is_reference)
        {
            // 如果返回值是引用类型，这里存储对象的地址
            T ref = static_cast<value_type&&>(value);//等价为完美转发
            m_storage.template emplace<stored_type>(std::addressof(ref));//取指针存储
        }
        else
        {
            // 如果是普通对象，直接完美转发构造
            m_storage.template emplace<stored_type>(std::forward<value_type>(value));
        }
    }

    // 针对 stored_type&& 的重载 ？
    auto return_value(stored_type&& value) -> void
        requires(not return_type_is_reference)
    {
        if constexpr (std::is_move_constructible_v<stored_type>)
        {
            m_storage.template emplace<stored_type>(std::move(value));
        }
        else
        {
            m_storage.template emplace<stored_type>(value);
        }
    }

    /**
     * @brief 获取结果 (左值引用版本)
     * 当以 co_await task 形式调用时触发
     */
    auto result() & -> decltype(auto)//引用限定符，只能被左值调用
    {
        if (std::holds_alternative<stored_type>(m_storage))
        {
            if constexpr (return_type_is_reference)
            {
                // 如果是引用类型，解引用指针返回 T&
                return static_cast<T>(*std::get<stored_type>(m_storage));//引用类型的话就正常传递引用出去
            }
            else
            {
                // 否则返回存储值的常量引用
                return static_cast<const T&>(std::get<stored_type>(m_storage));//普通变量的话尽量常量拷贝的形式传递出去
            }
        }
        else if (std::holds_alternative<std::exception_ptr>(m_storage))
        {
            // 如果存储的是异常，则重新抛出
            std::rethrow_exception(std::get<std::exception_ptr>(m_storage));
        }
        else
        {
            throw std::runtime_error{"The return value was never set, did you execute the coroutine?"};
        }
    }

    /**
     * @brief 获取结果 (常量左值引用版本)
     */
    auto result() const& -> decltype(auto)
    {
        if (std::holds_alternative<stored_type>(m_storage))
        {
            if constexpr (return_type_is_reference)
            {
                return static_cast<std::add_const_t<T>>(*std::get<stored_type>(m_storage));//引用类型的话就正常传递引用出去
            }
            else
            {
                return static_cast<const T&>(std::get<stored_type>(m_storage));//普通变量的话尽量常量拷贝的形式传递出去
            }
        }
        else if (std::holds_alternative<std::exception_ptr>(m_storage))
        {
            std::rethrow_exception(std::get<std::exception_ptr>(m_storage));
        }
        else
        {
            throw std::runtime_error{"The return value was never set, did you execute the coroutine?"};
        }
    }

    /**
     * @brief 获取结果 (右值引用版本)
     * 支持 co_await task 后的移动语义，允许转移返回值的所有权
     */
    auto result() && -> decltype(auto)
    {
        if (std::holds_alternative<stored_type>(m_storage))
        {
            if constexpr (return_type_is_reference)
            {
                return static_cast<T>(*std::get<stored_type>(m_storage));
            }
            else if constexpr (std::is_move_constructible_v<T>)
            {
                // 如果支持移动构造，将值移动出去 (Move out)
                return static_cast<T&&>(std::get<stored_type>(m_storage));
            }
            else
            {
                return static_cast<const T&&>(std::get<stored_type>(m_storage));
            }
        }
        else if (std::holds_alternative<std::exception_ptr>(m_storage))
        {
            std::rethrow_exception(std::get<std::exception_ptr>(m_storage));
        }
        else
        {
            throw std::runtime_error{"The return value was never set, did you execute the coroutine?"};
        }
    }

    /**
     * @brief 捕获并存储当前异常
     * 在 promise::unhandled_exception 中调用
     */
    auto set_exception() noexcept -> void { new (&m_storage) variant_type(std::current_exception()); }//current_exception捕获当前块内异常并返回异常指针 - palcement new在 m_storage构建存储异常指针

    inline auto value_ready() noexcept -> bool { return std::holds_alternative<stored_type>(m_storage); }

    inline auto value_exception() noexcept -> bool { return std::holds_alternative<std::exception_ptr>(m_storage); }

    inline auto value_unset() noexcept -> bool { return !value_ready() && !value_exception(); }

private:
    variant_type m_storage{};
};

/**
 * @brief 针对 POD (Plain Old Data) 类型的特化容器
 * 
 * 对于简单的基础类型（如 int, double），使用 union 比 std::variant 更高效。
 * 避免了 variant 复杂的类型检查开销。
 */
template<concepts::pod_type T>
struct container<T>
{
public:
    container() noexcept : m_state(value_state::none) {}
    
    // 析构函数：如果当前存储的是异常，需要手动调用析构函数
    // 因为 union 不会自动管理非平凡成员的生命周期
    ~container() noexcept
    {
        if (m_state == value_state::exception)
        {
            m_exception_ptr.~exception_ptr();
        }
    };

    // 存储返回值，直接赋值给 union 成员
    void return_value(T value) noexcept
    {
        m_value = value;
        m_state = value_state::value;
    }

    // 获取结果
    T result() noexcept
    {
        if (m_state == value_state::value)
        {
            return m_value;
        }
        else if (m_state == value_state::exception)
        {
            std::rethrow_exception(m_exception_ptr);
        }
        else
        {
            // 针对 POD 类型，未就绪时默认返回零值，而不是抛出异常（这可能是一个设计选择，或者是为了极致性能）
            // throw std::runtime_error{"The return value was never set, did you execute the coroutine?"};
            return T{};
        }
    }

    auto set_exception() noexcept -> void
    {
        m_exception_ptr = std::current_exception();
        m_state         = value_state::exception;
    }

    inline auto value_ready() noexcept -> bool { return m_state == value_state::value; }

    inline auto value_exception() noexcept -> bool { return m_state == value_state::exception; }

    inline auto value_unset() noexcept -> bool { return m_state == value_state::none; }

private:
    // 使用 union 节省内存，T 和 exception_ptr 共用同一块内存
    union
    {
        T                  m_value;
        std::exception_ptr m_exception_ptr;
    };
    
    // 手动维护状态机
    enum class value_state : uint8_t
    {
        none,
        value,
        exception
    } m_state;
};

}; // namespace coro::detail
