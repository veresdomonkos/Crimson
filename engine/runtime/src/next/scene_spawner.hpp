#pragma once
#include "crimson/runtime/next/container.hpp"
#include "crimson/runtime/next/game.hpp"
#include "crimson/runtime/next/spawner.hpp"

namespace crimson::next
{
    // The Spawner of one scope
    class SceneSpawner final : public Spawner, public Scoped
    {
    public:
        explicit SceneSpawner(Game& game) : m_game(game) {}

        void Attach(Container& scope) override { m_scope = &scope; }

        Entity Spawn(SceneID scene, const glm::vec3& position) override { return Spawn(scene, position, m_scope->Top()); }
        Entity Spawn(SceneID scene, const glm::vec3& position, Entity parent) override { return m_game.Spawn(scene, position, parent); }
    private:
        Game& m_game;
        Container* m_scope = nullptr;
    };

    inline void Describe(TypeBuilder<SceneSpawner>& spawner) { spawner.Named("Scene Spawner"); }
}
