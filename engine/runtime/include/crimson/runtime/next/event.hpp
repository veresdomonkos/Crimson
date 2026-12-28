#pragma once
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "crimson/runtime/next/callbacks.hpp"

namespace crimson::next
{
    // To end a subscription before its listener does. It doesn't have to be kept.
    class Subscription
    {
    public:
        Subscription() = default; // of nothing
        explicit Subscription(std::shared_ptr<Link> link) : m_link(std::move(link)) {}

        void Cancel()
        {
            if (m_link)
                m_link->Active = false;
        }

        [[nodiscard]] bool IsActive() const { return m_link && m_link->Active; }
    private:
        std::shared_ptr<Link> m_link;
    };

    // What happens to an object, as a member of it that others subscribe to: Event<Hit>, or Event<> for one that says nothing else.
    //
    //   m_health->Died.Subscribe(this, &DeathScreen::Show);
    //
    // A subscription ends with the listener's OnDisconnected, or with the event. Nothing is kept, so who comes later doesn't hear of
    // it. For what something is now, and not what happened, there is Reactive.
    template <typename... Ts>
    class Event
    {
        static_assert(sizeof...(Ts) <= 1);
    public:
        using Handler = std::function<void(const Ts&...)>;

        Event() = default;

        ~Event()
        {
            for (const std::shared_ptr<Entry>& entry : m_entries)
                entry->Active = false;
        }

        Event(const Event&) = delete;
        Event& operator=(const Event&) = delete;

        // The listener has to be connected, or nothing is subscribed, with an error
        Subscription Subscribe(Callbacks* listener, Handler call)
        {
            auto entry = std::make_shared<Entry>();
            entry->Listener = listener;
            entry->Call = std::move(call);

            if (!listener->Listen(entry))
                return {};

            Clean();
            m_entries.push_back(entry);
            return Subscription(std::move(entry));
        }

        template <std::derived_from<Callbacks> S, typename Method>
            requires std::is_member_function_pointer_v<Method> && std::invocable<Method, S&, const Ts&...>
        Subscription Subscribe(S* listener, Method method)
        {
            return Subscribe(listener, Handler([listener, method](const Ts&... value) { std::invoke(method, *listener, value...); }));
        }

        // Calls everyone at once, in the order they subscribed. Who subscribes in there hears of the next one.
        void Send(const Ts&... value)
        {
            ++m_sending;

            const std::size_t count = m_entries.size();
            for (std::size_t index = 0; index < count; ++index)
            {
                // A copy, as the list can grow in there
                const std::shared_ptr<Entry> entry = m_entries[index];
                if (entry->Active)
                    Guarded(*entry->Listener, "an event", [&] { entry->Call(value...); });
            }

            --m_sending;
            Clean();
        }
    private:
        struct Entry : Link
        {
            Callbacks* Listener = nullptr;
            Handler Call;
        };

        void Clean()
        {
            if (m_sending == 0)
                std::erase_if(m_entries, [](const std::shared_ptr<Entry>& entry) { return !entry->Active; });
        }
    private:
        std::vector<std::shared_ptr<Entry>> m_entries;
        int m_sending = 0; // how many Sends are in the list right now, one inside the other
    };
}
