#pragma once

#include <cstdint>
#include <deque>
#include <utility>
#include <variant>

namespace crimson
{
    // Objects that were destroyed but may still be used by the GPU, each with the last frame that may use it. Retired is a
    // std::variant of what is kept. When a frame is finished, and how an object is freed, is for the caller to say, so one
    // queue serves every backend.
    template <typename Retired>
    class RetireQueue
    {
    public:
        // The last frame never goes down from one call to the next, so the oldest entry is always at the front
        void Push(std::uint64_t lastFrame, Retired object) { m_entries.push_back({ lastFrame, std::move(object) }); }

        // Frees what the frames up to and including `finished` used, oldest first, and drops each right after its own free
        template <typename Free>
        void FreeThrough(std::uint64_t finished, Free&& free)
        {
            while (!m_entries.empty() && m_entries.front().LastFrame <= finished)
            {
                std::visit(free, m_entries.front().Object);
                m_entries.pop_front();
            }
        }

    private:
        struct Entry
        {
            std::uint64_t LastFrame = 0;
            Retired Object;
        };

        std::deque<Entry> m_entries;
    };
}
