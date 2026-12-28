#pragma once
#include <format>
#include <memory>
#include <utility>

#include <entt/core/type_info.hpp>

#include "crimson/runtime/next/event.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson::next
{
    // The two ends of a message that a scope declares (Builder::AddMessage), for what should know nothing of who sends or hears it.
    // Where knowing the sender is fine, an Event of it says more plainly who depends on whom.
    //
    // Like all in a scope, it is for what is under it: two scopes next to each other share a message that one above both declares.
    template <typename T>
    class Publisher
    {
    public:
        explicit Publisher(std::shared_ptr<Event<T>> event) : m_event(std::move(event)) {}

        // Whoever subscribed hears it at once, and nobody later
        void Publish(const T& message) { m_event->Send(message); }
    private:
        std::shared_ptr<Event<T>> m_event;
    };

    template <typename T>
    class Subscriber
    {
    public:
        explicit Subscriber(std::shared_ptr<Event<T>> event) : m_event(std::move(event)) {}

        // As with an Event
        template <typename S, typename Method>
        Subscription Subscribe(S* listener, Method method) { return m_event->Subscribe(listener, method); }
    private:
        std::shared_ptr<Event<T>> m_event;
    };

    template <typename T>
    void Describe(TypeBuilder<Publisher<T>>& publisher) { publisher.Named(std::format("Publisher<{}>", entt::type_name<T>::value())); }

    template <typename T>
    void Describe(TypeBuilder<Subscriber<T>>& subscriber) { subscriber.Named(std::format("Subscriber<{}>", entt::type_name<T>::value())); }
}
