#pragma once

#include <cstdint>
#include <list>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

namespace crimson
{
    // Objects that were destroyed but may still be used by the GPU. Each one is stamped with the frame number it was retired
    // in, and is released once the frames that could use it are over. What "over" means, and how an object is freed, is for
    // the caller to say, so one queue serves every backend.
    template <typename... Ts>
    class RetireQueue
    {
    public:
        template <typename T>
        void Push(std::uint64_t frame, T&& object)
        {
            m_entries.push_back(Entry{ frame, std::variant<Ts...>(std::in_place_type<std::remove_cvref_t<T>>, std::forward<T>(object)) });
        }

        // Releases the entries stamped below frame, in the order they were pushed: runs free on each one, then drops it
        template <typename Free>
        void ReleaseBefore(std::uint64_t frame, Free&& release)
        {
            for (auto entry = m_entries.begin(); entry != m_entries.end();)
            {
                if (entry->Frame >= frame)
                {
                    ++entry;
                    continue;
                }

                // Dropped at the end of this turn, before the next entry is freed
                std::variant<Ts...> object = std::move(entry->Object);
                entry = m_entries.erase(entry);
                std::visit(release, object);
            }
        }

        template <typename Free>
        void ReleaseAll(Free&& release)
        {
            while (!m_entries.empty())
            {
                std::variant<Ts...> object = std::move(m_entries.front().Object);
                m_entries.pop_front();
                std::visit(release, object);
            }
        }

        [[nodiscard]] bool Empty() const { return m_entries.empty(); }
        [[nodiscard]] std::size_t Size() const { return m_entries.size(); }

    private:
        struct Entry
        {
            std::uint64_t Frame = 0;
            std::variant<Ts...> Object;
        };

        // Nodes, as an entry is taken out from anywhere without moving the others, and a frame that frees nothing allocates nothing
        std::list<Entry> m_entries;
    };

    // The queue for the types of two tuples put together: what every backend has, and what only one backend has
    template <typename Base, typename Extra>
    struct RetireQueueOf;

    template <typename... A, typename... B>
    struct RetireQueueOf<std::tuple<A...>, std::tuple<B...>>
    {
        using Type = RetireQueue<A..., B...>;
    };

    template <typename Base, typename Extra>
    using RetireQueueFor = typename RetireQueueOf<Base, Extra>::Type;
}
