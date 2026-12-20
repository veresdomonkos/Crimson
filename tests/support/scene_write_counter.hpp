#pragma once
#include <cstddef>
#include <unordered_map>

#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/scene/scene_observer.hpp>
#include <crimson/types/type_info.hpp>

namespace crimson::tests
{
    // Counts the scene's component writes while it is the scene's observer, and passes every call on to the observer it
    // replaces, if the scene has one, which the editor's undo is, so the writes are still recorded. That observer is back
    // once it goes.
    class SceneWriteCounter final : public SceneObserver
    {
    public:
        explicit SceneWriteCounter(Scene& scene, SceneObserver* next = nullptr) : m_scene(scene), m_next(next) { m_scene.SetObserver(this); }
        ~SceneWriteCounter() override { m_scene.SetObserver(m_next); }

        SceneWriteCounter(const SceneWriteCounter&) = delete;
        SceneWriteCounter& operator=(const SceneWriteCounter&) = delete;

        // Of one component type, and of all of them
        [[nodiscard]] size_t Writes(const TypeInfo& component) const
        {
            const auto found = m_writes.find(&component);
            return found != m_writes.end() ? found->second : 0;
        }

        [[nodiscard]] size_t Writes() const
        {
            size_t total = 0;
            for (const auto& [type, count] : m_writes)
                total += count;

            return total;
        }

        void BeforeComponentWrite(Entity entity, const TypeInfo& component) override
        {
            ++m_writes[&component];

            if (m_next)
                m_next->BeforeComponentWrite(entity, component);
        }

        void BeforePlaceWrite(Entity entity) override
        {
            if (m_next)
                m_next->BeforePlaceWrite(entity);
        }

        void AfterCreate(Entity entity) override
        {
            if (m_next)
                m_next->AfterCreate(entity);
        }

        void BeforeDestroy(Entity entity) override
        {
            if (m_next)
                m_next->BeforeDestroy(entity);
        }

        void BeforeSettingsWrite() override
        {
            if (m_next)
                m_next->BeforeSettingsWrite();
        }
    private:
        Scene& m_scene;
        SceneObserver* m_next;
        std::unordered_map<const TypeInfo*, size_t> m_writes;
    };
}
