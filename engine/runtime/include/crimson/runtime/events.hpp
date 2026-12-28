#pragma once
#include <algorithm>
#include <concepts>
#include <cstddef>
#include <format>
#include <memory>
#include <ranges>
#include <span>
#include <vector>

#include <entt/core/type_info.hpp>

#include "crimson/runtime/system_run.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    // What can be sent: it says which entities it is about, with an EntitiesIn next to it
    template <typename T>
    concept SendableEvent = std::copyable<T> && requires(const T& event)
    {
        { EntitiesIn(event) } -> std::convertible_to<std::span<const ConstEntity>>;
    };

    // What one run of a system has of one kind of event
    template <typename T>
    class EventQueue final : public EventInbox
    {
    public:
        explicit EventQueue(const SystemRun& run) : Run(run) {}

        void TakeNew() override
        {
            Read.clear();
            Read.swap(Unread);
        }

        const SystemRun& Run;
        std::vector<T> Unread; // sent since the run last ran
        std::vector<T> Read;   // what it goes through, so what is sent while it runs waits for the next time
    };

    // As a parameter of a system, what was sent since it last ran, in the order it was sent, in any stage:
    //
    //   void PlayLandings(const Events<Collision>& collisions);
    //
    // Only what is about an entity in the system's part of the scene, or one of it that the system heard about and that is destroyed
    // by now, and everything in the engine's scope. An entity of an event may be gone, so it is tested before it is used.
    template <typename T>
    class Events
    {
    public:
        using Type = T;

        explicit Events(const std::vector<T>& events) : m_events(events) {}

        [[nodiscard]] auto begin() const { return m_events.begin(); }
        [[nodiscard]] auto end() const { return m_events.end(); }
        [[nodiscard]] bool empty() const { return m_events.empty(); }
        [[nodiscard]] std::size_t size() const { return m_events.size(); }
    private:
        const std::vector<T>& m_events;
    };

    // The service that systems' Events come from, which whoever sends them adds to its scope. A system that asks for the Events
    // without it waits, as for any service.
    template <SendableEvent T>
    class EventSource
    {
    public:
        void Send(const T& event)
        {
            std::erase_if(m_queues, [](const std::weak_ptr<EventQueue<T>>& queue) { return queue.expired(); });

            for (const std::weak_ptr<EventQueue<T>>& weak : m_queues)
            {
                const std::shared_ptr<EventQueue<T>> queue = weak.lock();

                // One that a run above covers doesn't run, so nothing would ever take what is kept for it
                if (queue->Run.IsCovered())
                    queue->Unread.clear();
                else if (queue->Hear(queue->Run, EntitiesIn(event)))
                    queue->Unread.push_back(event);
            }
        }

        // For the sender, once it has sent all there is about what is destroyed by now. The runs keep those until then.
        void ForgetDestroyed()
        {
            for (const std::weak_ptr<EventQueue<T>>& weak : m_queues)
            {
                if (const std::shared_ptr<EventQueue<T>> queue = weak.lock())
                    queue->ForgetDestroyed();
            }
        }

        // For the Game, when it has found the services of a run. What is sent from then on is the run's.
        void Subscribe(SystemRun& run)
        {
            std::shared_ptr<EventInbox>& inbox = run.Inboxes[entt::type_hash<T>::value()];
            if (inbox && std::ranges::any_of(m_queues, [&](const auto& queue) { return queue.lock() == inbox; }))
                return;

            // A new one, as the one it had is of another source, which stops sending to it when that goes
            auto queue = std::make_shared<EventQueue<T>>(run);
            m_queues.push_back(queue);
            inbox = std::move(queue);
        }
    private:
        std::vector<std::weak_ptr<EventQueue<T>>> m_queues; // the runs own them
    };

    template <SendableEvent T>
    void Describe(TypeBuilder<EventSource<T>>& source)
    {
        source.Named(std::format("Event Source of {}", entt::type_name<T>::value()));
    }
}
