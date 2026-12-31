#pragma once
#include "crimson/game/container.hpp"
#include "crimson/game/game.hpp"
#include "crimson/game/spawner.hpp"

namespace crimson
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
