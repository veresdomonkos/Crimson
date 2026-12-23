#pragma once
#include <vector>

#include <crimson/scene/scene.hpp>

namespace crimson::tests
{
    // What is right under the root, in order
    inline const std::vector<entt::entity>& UnderRoot(const SceneEntities& entities)
    {
        return entities.GetRoot().Get<RelationshipComponent>().Children;
    }

    inline const std::vector<entt::entity>& UnderRoot(const Scene& scene)
    {
        return UnderRoot(scene.Entities());
    }
}
