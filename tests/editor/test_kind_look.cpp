#include <catch2/catch_test_macros.hpp>

#include <crimson/physics/physics_components.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/scene.hpp>

#include "crimson/editor/panels/kind_look.hpp"

using namespace crimson;
using namespace crimson::editor;

TEST_CASE("An entity is shown as the first kind that it is", "[editor]")
{
    Scene scene;
    Entity entity = scene.CreateEntity("Thing", scene.GetRoot());

    CHECK(KindOf(scene.GetRoot()) == EntityKind::Scene);
    CHECK(KindOf(entity) == EntityKind::Empty);

    // Each one added comes before those it already has
    entity.Emplace<TriggerComponent>();
    CHECK(KindOf(entity) == EntityKind::Physics);

    entity.Emplace<ColliderComponent>();
    CHECK(KindOf(entity) == EntityKind::Physics);

    entity.Emplace<MeshRendererComponent>();
    CHECK(KindOf(entity) == EntityKind::Mesh);

    entity.Emplace<LightComponent>();
    CHECK(KindOf(entity) == EntityKind::Light);

    entity.Emplace<CameraComponent>();
    CHECK(KindOf(entity) == EntityKind::Camera);
}
