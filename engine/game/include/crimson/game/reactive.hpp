#pragma once
#include <concepts>
#include <functional>
#include <utility>

#include "crimson/game/callbacks.hpp"
#include "crimson/game/event.hpp"

namespace crimson
{
    // A value that others can follow, as a member of the object it belongs to. It is read like the value, and only its Owner writes
    // it, also like the value:
    //
    //   class PlayerHealth
    //   {
    //   public:
    //       Reactive<int, PlayerHealth> Points{ 100 };
    //       void Damage(int amount) { Points = Points - amount; }
    //   };
    template <std::equality_comparable T, typename Owner>
    class Reactive
    {
    public:
        Reactive() = default;
        explicit Reactive(T value) : m_value(std::move(value)) {}

        [[nodiscard]] const T& Get() const { return m_value; }
        operator const T&() const { return m_value; }

        // Calls it at once with the value there is, and then each time that it is another one
        template <std::derived_from<Callbacks> S, typename Method>
        Subscription Subscribe(S* listener, Method method)
        {
            const Subscription made = m_changed.Subscribe(listener, method);
            if (made.IsActive())
                Guarded(*listener, "an event", [&] { std::invoke(method, *listener, m_value); });

            return made;
        }
    private:
        friend Owner;

        Reactive& operator=(T value)
        {
            if (value != m_value)
            {
                m_value = std::move(value);
                m_changed.Send(m_value);
            }

            return *this;
        }
    private:
        T m_value{};
        Event<T> m_changed;
    };
}
