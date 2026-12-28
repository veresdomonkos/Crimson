#pragma once
#include <cstdint>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // What is new of a component since a reader last took it
    template <typename T>
    class Changes
    {
    public:
        explicit Changes(const SceneEntities& entities) : m_entities(entities) {}

        // The ones that lost it or were destroyed. They may not exist any more, so they are only keys, to find what was kept for
        // them. One that got it again is in Added too, so go through these first.
        [[nodiscard]] std::span<const entt::entity> Removed() const { return m_removed; }

        // The ones that got it, which the first time is all of them
        [[nodiscard]] auto Added() const { return ThatHaveIt(m_added); }

        // The ones that had it already, and where it was written, however often
        [[nodiscard]] auto Changed() const { return ThatHaveIt(m_changed); }
    private:
        template <typename U>
        friend class ChangeReader;

        // Without those that lost it while the reader went through them
        [[nodiscard]] auto ThatHaveIt(const std::vector<entt::entity>& handles) const
        {
            return handles
                | std::views::transform([&entities = m_entities](entt::entity handle) { return entities.GetEntity(handle); })
                | std::views::filter([](ConstEntity entity) { return entity && entity.Has<T>(); });
        }
    private:
        const SceneEntities& m_entities;
        std::vector<entt::entity> m_added;
        std::vector<entt::entity> m_changed;
        std::vector<entt::entity> m_removed;
    };

    // Notes what is new of a component for one part of a frame, which sees everything once, and also what it wrote itself the next
    // time. Each part has its own, so what one takes the others still get.
    template <typename T>
    class ChangeReader
    {
    public:
        explicit ChangeReader(SceneEntities& entities) : m_entities(entities), m_taken(entities)
        {
            // Made before it follows: this brings a derived component up to date, which announces entities it doesn't know yet
            const auto existing = std::as_const(m_entities).View<T>();
            m_entities.Follow<T>(*this);

            for (const entt::entity entity : existing)
                OnAdded(entity);
        }

        ~ChangeReader() { m_entities.Unfollow<T>(*this); }

        ChangeReader(const ChangeReader&) = delete;
        ChangeReader& operator=(const ChangeReader&) = delete;

        // What is new since the last time, which lasts until the next
        const Changes<T>& Take()
        {
            // What is new of a derived component is only announced when it is brought up to date
            if constexpr (DerivedComponent<T>)
                static_cast<void>(m_entities.View<T>());

            m_taken.m_added.clear();
            m_taken.m_changed.clear();
            m_taken.m_removed.clear();
            std::swap(m_taken.m_removed, m_removed);

            for (const entt::entity entity : m_noted)
            {
                // It can be gone by now, or be the second note of one that came back
                if (!m_news.contains(entity) || m_news.get(entity) == News::None)
                    continue;

                News& news = m_news.get(entity);
                (news == News::Added ? m_taken.m_added : m_taken.m_changed).push_back(entity);
                news = News::None;
            }

            m_noted.clear();
            return m_taken;
        }

        // As a ComponentFollower
        void OnAdded(entt::entity entity)
        {
            m_news.emplace(entity, News::Added);
            m_noted.push_back(entity);
        }

        void OnChanged(entt::entity entity)
        {
            News& news = m_news.get(entity);
            if (news != News::None)
                return;

            news = News::Changed;
            m_noted.push_back(entity);
        }

        void OnRemoved(entt::entity entity)
        {
            // One that wasn't taken yet was never there
            if (m_news.get(entity) != News::Added)
                m_removed.push_back(entity);

            m_news.erase(entity);
        }
    private:
        enum class News : uint8_t { None, Added, Changed };

        SceneEntities& m_entities;
        Changes<T> m_taken;

        entt::storage<News> m_news; // of each entity that has it, what wasn't taken yet
        std::vector<entt::entity> m_noted;
        std::vector<entt::entity> m_removed;
    };
}
