#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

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

        // Releases the entries stamped below frame, in the order they were pushed: runs free on each one, then drops it. The
        // queue is whole again before any runs, so a release that retires something only adds to it.
        template <typename Free>
        void ReleaseBefore(std::uint64_t frame, Free&& release)
        {
            std::size_t kept = 0;

            for (std::size_t read = 0; read < m_entries.size(); ++read)
            {
                if (m_entries[read].Frame < frame)
                    m_releasing.push_back(std::move(m_entries[read].Object));
                else if (kept++ != read)
                    m_entries[kept - 1] = std::move(m_entries[read]);
            }

            m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(kept), m_entries.end());
            ReleaseTaken(release);
        }

        template <typename Free>
        void ReleaseAll(Free&& release)
        {
            // Again for what the releases retired
            while (!m_entries.empty())
            {
                for (Entry& entry : m_entries)
                    m_releasing.push_back(std::move(entry.Object));

                m_entries.clear();
                ReleaseTaken(release);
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

        // Frees what was taken out of the queue, in order, and drops each object right after its own release
        template <typename Free>
        void ReleaseTaken(Free& release)
        {
            for (std::optional<std::variant<Ts...>>& object : m_releasing)
            {
                std::visit(release, *object);
                object.reset();
            }

            m_releasing.clear();
        }

        // Contiguous, and a frame that frees nothing moves and allocates nothing. Entries leave from the middle, as an object a
        // frame itself uses is stamped one later (RetireAfterFrame).
        std::vector<Entry> m_entries;

        // What is being released, kept for its memory
        std::vector<std::optional<std::variant<Ts...>>> m_releasing;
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
