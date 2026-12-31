#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <filesystem>
#include <iterator>
#include <string>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/scene_camera.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/physics/physics_components.hpp>

#include "scene_internal.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;

static void CheckNear(const glm::vec3& a, const glm::vec3& b)
{
    CHECK(a.x == Approx(b.x).margin(0.0001));
    CHECK(a.y == Approx(b.y).margin(0.0001));
    CHECK(a.z == Approx(b.z).margin(0.0001));
}

static void CheckNear(const glm::mat4& a, const glm::mat4& b, float margin = 0.0001f)
{
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            CHECK(a[column][row] == Approx(b[column][row]).margin(margin));
}

namespace
{
    // The mesh of the boxes: a cube from -1 to 1 that raycasts can hit, with no GPU behind it
    constexpr std::string_view kBoxObj =
        "v -1 -1 -1\nv 1 -1 -1\nv 1 1 -1\nv -1 1 -1\nv -1 -1 1\nv 1 -1 1\nv 1 1 1\nv -1 1 1\n"
        "f 1 3 2\nf 1 4 3\nf 5 6 7\nf 5 7 8\nf 1 2 6\nf 1 6 5\nf 4 7 3\nf 4 8 7\nf 1 5 8\nf 1 8 4\nf 2 3 7\nf 2 7 6\n";

    struct BoxFixture
    {
        TempFolder Temp;
        std::filesystem::path BoxFile = Temp.Write("box.obj", kBoxObj); // before the manager, for it to find the file
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
    };
}

static Entity CreateBox(Scene& scene, AssetManager& assets, const char* name, const glm::vec3& position, const glm::vec3& scale = glm::vec3(1.0f))
{
    const Entity entity = scene.CreateEntity(name);
    entity.Patch<TransformComponent>([&](TransformComponent& transform)
    {
        transform.Position = position;
        transform.Scale = scale;
    });

    entity.Emplace<MeshRendererComponent>(MeshRendererComponent{ .MeshAsset = assets.Load<Mesh>("box.obj") });

    return entity;
}

static void Place(Entity entity, const glm::vec3& position)
{
    entity.Patch<TransformComponent>([&](TransformComponent& transform) { transform.Position = position; });
}

static ConstEntity Hit(const Scene& scene, const glm::vec3& origin, const glm::vec3& direction, const AssetManager& assets)
{
    const std::optional<RaycastHit> hit = scene.Raycast(origin, direction, assets);
    return hit ? hit->Entity : ConstEntity{};
}

static glm::vec3 WorldPosition(ConstEntity entity)
{
    return glm::vec3(entity.Get<WorldTransformComponent>().Matrix[3]);
}

static int s_updates = 0;

static void CountUpdate(entt::registry&, entt::entity)
{
    ++s_updates;
}

TEST_CASE("An entity the editor makes has a name, an id, a transform and a relationship, and is active", "[scene]")
{
    Scene scene;
    const Entity entity = scene.CreateEntity("Thing");

    CHECK(entity);
    CHECK(entity.Get<NameComponent>().Name == "Thing");
    CHECK(entity.Get<IdComponent>().Id);
    CHECK(entity.Has<TransformComponent>());
    CHECK(entity.Has<RelationshipComponent>());
    CHECK_FALSE(entity.Has<InactiveComponent>());
    REQUIRE(UnderRoot(scene).size() == 1);
    CHECK(UnderRoot(scene)[0] == entity.GetRaw());
}

TEST_CASE("An entity made without a name has none, as a runtime spawn has", "[scene]")
{
    Scene scene;
    const EntityID id = EntityID::Generate();
    const Entity entity = scene.Entities().Create(id, scene.Entities().GetRoot());

    CHECK(entity.Get<IdComponent>().Id == id);
    CHECK(entity.Has<TransformComponent>());
    CHECK(entity.Has<RelationshipComponent>());
    CHECK_FALSE(entity.Has<NameComponent>());
    CHECK_FALSE(entity.Has<InactiveComponent>());

    // Found by its id like any other
    CHECK(scene.FindEntity(id) == entity);
}

TEST_CASE("An entity is found by its id for as long as it is there", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);
    const Entity other = scene.CreateEntity("Other");
    const EntityID parentId = parent.Get<IdComponent>().Id;
    const EntityID childId = child.Get<IdComponent>().Id;
    const EntityID otherId = other.Get<IdComponent>().Id;

    CHECK(scene.FindEntity(childId) == child);
    CHECK_FALSE(scene.FindEntity(EntityID{}));

    SECTION("Destroying it takes what is under it along")
    {
        scene.DestroyEntity(parent);

        CHECK_FALSE(scene.FindEntity(parentId));
        CHECK_FALSE(scene.FindEntity(childId));
        CHECK(scene.FindEntity(otherId) == other);
    }

    SECTION("Clearing the scene")
    {
        scene.Clear();
        CHECK_FALSE(scene.FindEntity(otherId));
    }

    SECTION("Moving the entities somewhere else")
    {
        SceneEntities moved = std::move(scene.Entities());

        REQUIRE(moved.FindEntity(childId));
        CHECK(moved.FindEntity(childId).Get<NameComponent>().Name == "Child");
    }

    SECTION("Of two with the same id it is the first, which the second doesn't take along")
    {
        const Entity second = scene.Entities().Create("Second", otherId, scene.Entities().GetRoot());

        CHECK(scene.FindEntity(otherId) == other);
        scene.DestroyEntity(second);
        CHECK(scene.FindEntity(otherId) == other);
    }
}

TEST_CASE("A scene always has one root, which everything is under", "[scene]")
{
    Scene scene;
    const Entity root = scene.GetRoot();
    REQUIRE(root);
    CHECK(root.Get<IdComponent>().Id);
    CHECK_FALSE(root.Has<NameComponent>());
    CHECK((root.Get<RelationshipComponent>().Parent == entt::null));

    const Entity a = scene.CreateEntity("A");
    const Entity b = scene.CreateEntity("B", a);
    CHECK(a.Get<RelationshipComponent>().Parent == root.GetRaw());

    SECTION("It can't be put under another entity, and nothing goes next to it")
    {
        CHECK_FALSE(scene.SetParent(root, a));
        CHECK_FALSE(scene.Move(root, b, 0));
        CHECK_FALSE(scene.SetParent(b, Entity{}));
        CHECK_FALSE(scene.Move(a, Entity{}, 0));

        CHECK((root.Get<RelationshipComponent>().Parent == entt::null));
        CHECK(b.Get<RelationshipComponent>().Parent == a.GetRaw());
        CHECK(UnderRoot(scene) == std::vector{ a.GetRaw() });
    }

    SECTION("Clearing leaves another one")
    {
        const EntityID before = root.Get<IdComponent>().Id;
        scene.Clear();

        CHECK_FALSE(root);
        REQUIRE(scene.GetRoot());
        CHECK(scene.GetRoot().Get<IdComponent>().Id != before);
        CHECK(UnderRoot(scene).empty());
        CHECK(std::ranges::distance(scene.View<IdComponent>()) == 1);
    }

    SECTION("Its transform moves all that is under it")
    {
        Place(root, glm::vec3(1.0f, 0.0f, 0.0f));
        CHECK(WorldPosition(b) == glm::vec3(1.0f, 0.0f, 0.0f));

        // Where the gizmo puts it is where it is, as it has no parent
        glm::mat4 world(1.0f);
        world[3] = glm::vec4(5.0f, 6.0f, 7.0f, 1.0f);
        CHECK(scene.ToLocal(root, world).Position == glm::vec3(5.0f, 6.0f, 7.0f));
    }
}

TEST_CASE("A default entity is invalid", "[scene]")
{
    CHECK_FALSE(Entity{});
}

TEST_CASE("A child is listed by its parent, and not by the root", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);

    CHECK(UnderRoot(scene).size() == 1);
    CHECK(child.Get<RelationshipComponent>().Parent == parent.GetRaw());
    CHECK(parent.Get<RelationshipComponent>().Children == std::vector{ child.GetRaw() });
}

TEST_CASE("Destroying an entity also destroys its children", "[scene]")
{
    Scene scene;
    const Entity root = scene.CreateEntity("Root");
    const Entity keep = scene.CreateEntity("Keep");
    const Entity child = scene.CreateEntity("Child", root);
    const Entity grandchild = scene.CreateEntity("Grandchild", child);

    scene.DestroyEntity(root);

    CHECK_FALSE(root);
    CHECK_FALSE(child);
    CHECK_FALSE(grandchild);
    CHECK(keep);
    REQUIRE(UnderRoot(scene).size() == 1);
    CHECK(UnderRoot(scene)[0] == keep.GetRaw());

    SECTION("Destroying it again does nothing")
    {
        scene.DestroyEntity(root);
        CHECK(keep);
    }
}

TEST_CASE("Destroying an entity with children leaves its siblings in their order", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity first = scene.CreateEntity("First", parent);
    const Entity gone = scene.CreateEntity("Gone", parent);
    const Entity last = scene.CreateEntity("Last", parent);
    const Entity under = scene.CreateEntity("Under", scene.CreateEntity("Child", gone));

    scene.DestroyEntity(gone);

    CHECK_FALSE(under);
    CHECK(parent.Get<RelationshipComponent>().Children == std::vector{ first.GetRaw(), last.GetRaw() });
}

TEST_CASE("Destroying a child removes it from its parent", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);

    scene.DestroyEntity(child);

    CHECK(parent);
    CHECK(parent.Get<RelationshipComponent>().Children.empty());
}

TEST_CASE("Reparenting refuses to make a loop", "[scene]")
{
    Scene scene;
    const Entity a = scene.CreateEntity("A");
    const Entity b = scene.CreateEntity("B", a);
    const Entity c = scene.CreateEntity("C", b);

    CHECK_FALSE(scene.SetParent(a, a));
    CHECK_FALSE(scene.SetParent(a, c));

    CHECK(a.Get<RelationshipComponent>().Parent == scene.GetRoot().GetRaw());
    CHECK(c.Get<RelationshipComponent>().Parent == b.GetRaw());
}

TEST_CASE("An entity that is gone can't be reparented", "[scene]")
{
    Scene scene;
    const Entity a = scene.CreateEntity("A");
    const Entity b = scene.CreateEntity("B");

    scene.DestroyEntity(a);

    CHECK_FALSE(scene.SetParent(a, b));
    CHECK(b.Get<RelationshipComponent>().Children.empty());
    CHECK(UnderRoot(scene).size() == 1);
}

TEST_CASE("Nothing goes under a parent that is gone", "[scene]")
{
    Scene scene;
    const Entity a = scene.CreateEntity("A");
    const Entity p = scene.CreateEntity("P");
    a.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });

    scene.DestroyEntity(p);

    CHECK_FALSE(scene.SetParent(a, p));
    CHECK(a.Get<RelationshipComponent>().Parent == scene.GetRoot().GetRaw());
    CheckNear(a.Get<TransformComponent>().Position, glm::vec3(1.0f, 2.0f, 3.0f));
}

TEST_CASE("A stale handle doesn't move the entity that reused its slot", "[scene]")
{
    Scene scene;
    const Entity a = scene.CreateEntity("A");
    const Entity other = scene.CreateEntity("Other");
    const entt::entity old = a.GetRaw();

    scene.DestroyEntity(a);
    const Entity c = scene.CreateEntity("C");

    CHECK_FALSE(scene.SetParent(scene.GetEntity(old), other));
    CHECK(c.Get<RelationshipComponent>().Parent == scene.GetRoot().GetRaw());
}

TEST_CASE("Reparenting keeps the entity where it is in the world", "[scene]")
{
    Scene scene;

    const Entity parent = scene.CreateEntity("Parent");
    parent.Patch<TransformComponent>([&](TransformComponent& parentTransform)
    {
        parentTransform.Position = glm::vec3(10.0f, 0.0f, 0.0f);
        parentTransform.Rotation = glm::quat(glm::radians(glm::vec3(0.0f, 40.0f, 0.0f)));
        parentTransform.Scale = glm::vec3(2.0f);
    });

    const Entity entity = scene.CreateEntity("Entity");
    entity.Patch<TransformComponent>([&](TransformComponent& transform)
    {
        transform.Position = glm::vec3(1.0f, 2.0f, 3.0f);
        transform.Rotation = glm::quat(glm::radians(glm::vec3(30.0f, 0.0f, 0.0f)));
    });

    const glm::mat4 before = entity.Get<WorldTransformComponent>().Matrix;

    REQUIRE(scene.SetParent(entity, parent));
    CHECK(entity.Get<RelationshipComponent>().Parent == parent.GetRaw());
    CheckNear(entity.Get<WorldTransformComponent>().Matrix, before);

    SECTION("And back under the root")
    {
        REQUIRE(scene.SetParent(entity, scene.GetRoot()));
        CHECK(entity.Get<RelationshipComponent>().Parent == scene.GetRoot().GetRaw());
        CHECK(UnderRoot(scene).size() == 2);
        CheckNear(entity.Get<WorldTransformComponent>().Matrix, before);
    }
}

TEST_CASE("Reparenting under a parent turned exactly 90 degrees is as exact as under any other", "[scene]")
{
    Scene scene;

    const Entity parent = scene.CreateEntity("Parent");
    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Rotation = glm::quat(glm::radians(glm::vec3(0.0f, 90.0f, 0.0f))); });

    const Entity entity = scene.CreateEntity("Entity");
    entity.Patch<TransformComponent>([&](TransformComponent& c) { c.Rotation = glm::quat(glm::radians(glm::vec3(30.0f, 0.0f, 0.0f))); });

    const glm::mat4 before = entity.Get<WorldTransformComponent>().Matrix;

    REQUIRE(scene.SetParent(entity, parent));
    CheckNear(entity.Get<WorldTransformComponent>().Matrix, before);
}

TEST_CASE("World transforms combine the parents", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);

    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Scale = glm::vec3(2.0f); });
    child.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(0.0f, 3.0f, 0.0f); });

    CHECK(WorldPosition(child) == glm::vec3(1.0f, 6.0f, 0.0f));
}

TEST_CASE("A world transform is current right after every kind of change", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);
    const Entity grandchild = scene.CreateEntity("Grandchild", child);

    Place(grandchild, glm::vec3(0.0f, 0.0f, 1.0f));
    CHECK(WorldPosition(grandchild) == glm::vec3(0.0f, 0.0f, 1.0f));

    SECTION("Moving what is above it")
    {
        Place(parent, glm::vec3(1.0f, 0.0f, 0.0f));
        CHECK(WorldPosition(grandchild) == glm::vec3(1.0f, 0.0f, 1.0f));

        // In either order, with one of them under the other
        Place(child, glm::vec3(0.0f, 2.0f, 0.0f));
        Place(parent, glm::vec3(3.0f, 0.0f, 0.0f));
        CHECK(WorldPosition(grandchild) == glm::vec3(3.0f, 2.0f, 1.0f));
    }

    SECTION("Writing by the component's TypeInfo")
    {
        parent.Patch(TypeOf<TransformComponent>(), [](MutAnyPtr component) { component.As<TransformComponent>().Position.x = 4.0f; });
        CHECK(WorldPosition(grandchild) == glm::vec3(4.0f, 0.0f, 1.0f));
    }

    SECTION("Copying a transform onto one above it")
    {
        const Entity other = scene.CreateEntity("Other");
        Place(other, glm::vec3(5.0f, 0.0f, 0.0f));

        scene.Entities().CopyComponent(TypeOf<TransformComponent>(), scene.Entities(), other.GetRaw(), parent.GetRaw());
        CHECK(WorldPosition(grandchild) == glm::vec3(5.0f, 0.0f, 1.0f));
    }

    SECTION("Moving after it was put under another parent, and out of it")
    {
        const Entity other = scene.CreateEntity("Other");
        Place(other, glm::vec3(5.0f, 0.0f, 0.0f));

        REQUIRE(scene.SetParent(child, other));
        CHECK(WorldPosition(grandchild) == glm::vec3(0.0f, 0.0f, 1.0f));

        Place(other, glm::vec3(6.0f, 0.0f, 0.0f));
        Place(parent, glm::vec3(100.0f, 0.0f, 0.0f));
        CHECK(WorldPosition(grandchild) == glm::vec3(1.0f, 0.0f, 1.0f));

        REQUIRE(scene.SetParent(child, scene.GetRoot()));
        Place(other, glm::vec3(0.0f));
        CHECK(WorldPosition(grandchild) == glm::vec3(1.0f, 0.0f, 1.0f));
    }

    SECTION("Through a scene that can only be read")
    {
        Place(parent, glm::vec3(1.0f, 0.0f, 0.0f));

        const Scene& reading = scene;
        CHECK(WorldPosition(reading.GetEntity(grandchild.GetRaw())) == glm::vec3(1.0f, 0.0f, 1.0f));
    }

    SECTION("Named with const, as EnTT code often does")
    {
        // Moved before each read, as any one of them works it out for the others
        Place(parent, glm::vec3(1.0f, 0.0f, 0.0f));
        CHECK(grandchild.Get<const WorldTransformComponent>().Matrix[3].x == 1.0f);

        Place(parent, glm::vec3(2.0f, 0.0f, 0.0f));
        CHECK(grandchild.TryGet<const WorldTransformComponent>()->Matrix[3].x == 2.0f);

        Place(parent, glm::vec3(3.0f, 0.0f, 0.0f));
        for (const auto [handle, world] : scene.View<const WorldTransformComponent>().each())
            CHECK(world.Matrix[3].x == (handle == scene.GetRoot().GetRaw() ? 0.0f : 3.0f));
    }
}

TEST_CASE("World transforms can be read while a loop over them changes the scene", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");

    constexpr int kChildren = 10;
    for (int index = 0; index < kChildren; ++index)
        Place(scene.CreateEntity("Child", parent), glm::vec3(0.0f, static_cast<float>(index), 0.0f));

    int visited = 0;

    for (const auto [handle, transform, world] : scene.View<TransformComponent, WorldTransformComponent>().each())
    {
        // The root is the one that doesn't move with the parent
        if (handle == scene.GetRoot().GetRaw())
            continue;

        ++visited;
        Place(parent, glm::vec3(static_cast<float>(visited), 0.0f, 0.0f));

        // More than one page of components, so that what is looped over grows meanwhile
        for (int index = 0; index < 200; ++index)
            scene.CreateEntity("Made in the loop", parent);

        // What the view gave is the component itself, so it follows too
        const float x = scene.GetEntity(handle).Get<WorldTransformComponent>().Matrix[3].x;
        CHECK(x == static_cast<float>(visited));
        CHECK(world.Matrix[3].x == x);
    }

    // Not what was made in the loop
    CHECK(visited == kChildren + 1);
}

TEST_CASE("Only what changed, and what is under it, is worked out again", "[scene]")
{
    Scene scene;
    const Entity moved = scene.CreateEntity("Moved");
    const Entity child = scene.CreateEntity("Child", moved);
    const Entity still = scene.CreateEntity("Still");
    scene.CreateEntity("Under it", still);
    CHECK(WorldPosition(child) == glm::vec3(0.0f));

    s_updates = 0;
    SceneInternal::Registry(scene.Entities()).on_update<WorldTransformComponent>().connect<&CountUpdate>();

    // Each of them once, though both changed
    Place(child, glm::vec3(0.0f, 1.0f, 0.0f));
    Place(moved, glm::vec3(1.0f, 0.0f, 0.0f));
    CHECK(WorldPosition(child) == glm::vec3(1.0f, 1.0f, 0.0f));
    CHECK(s_updates == 2);

    // Nothing changed since
    CHECK(WorldPosition(still) == glm::vec3(0.0f));
    CHECK(s_updates == 2);
}

TEST_CASE("A slot that an inactive entity left is used again", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity gone = scene.CreateEntity("Gone", parent);
    gone.Emplace<InactiveComponent>();

    SECTION("Destroyed")
    {
        CHECK(gone.Has<InactiveInHierarchyComponent>());
        scene.DestroyEntity(gone);
    }

    SECTION("Destroyed before anything was read")
    {
        scene.DestroyEntity(gone);
    }

    SECTION("With the whole scene cleared")
    {
        scene.Clear();
        scene.CreateEntity("In the other slot");
    }

    const Entity made = scene.CreateEntity("Made");
    REQUIRE(entt::to_entity(made.GetRaw()) == entt::to_entity(gone.GetRaw()));
    Place(made, glm::vec3(1.0f, 2.0f, 3.0f));

    CHECK_FALSE(gone);
    CHECK(WorldPosition(made) == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK_FALSE(made.Has<InactiveInHierarchyComponent>());
}

TEST_CASE("Entities that were moved to another place still follow their parents", "[scene]")
{
    const auto fill = [](SceneEntities& entities)
    {
        const Entity parent = entities.Create("Parent", EntityID::Generate(), entities.GetRoot());
        entities.Create("Child", EntityID::Generate(), parent);
        Place(parent, glm::vec3(1.0f, 0.0f, 0.0f));
    };

    const auto check = [](SceneEntities& entities)
    {
        const Entity parent = entities.GetEntity(UnderRoot(entities)[0]);
        const Entity child = entities.GetEntity(parent.Get<RelationshipComponent>().Children[0]);

        CHECK(WorldPosition(child).x == 1.0f);

        Place(parent, glm::vec3(2.0f, 0.0f, 0.0f));
        CHECK(WorldPosition(child).x == 2.0f);

        child.Emplace<InactiveComponent>();
        CHECK(child.Has<InactiveInHierarchyComponent>());
        entities.Destroy(child);

        const Entity reused = entities.Create("Child", EntityID::Generate(), parent);
        REQUIRE(entt::to_entity(reused.GetRaw()) == entt::to_entity(child.GetRaw()));
        CHECK(WorldPosition(reused).x == 2.0f);
        CHECK_FALSE(reused.Has<InactiveInHierarchyComponent>());

        // Not read before the next move
        Place(parent, glm::vec3(1.0f, 0.0f, 0.0f));
    };

    SceneEntities first;
    fill(first);
    SceneEntities constructed = std::move(first);

    // The same handles where it was moved from, so an update of the wrong registry would find them there
    first = SceneEntities{};
    fill(first);

    check(constructed);
    check(first);

    SceneEntities assigned;
    assigned.Create("Replaced", EntityID::Generate(), assigned.GetRoot());
    assigned = std::move(constructed);
    check(assigned);
}

TEST_CASE("ToLocal gives the transform that puts an entity at a world matrix", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    parent.Patch<TransformComponent>([](TransformComponent& c)
    {
        c.Position = glm::vec3(10.0f, 0.0f, 0.0f);
        c.Rotation = glm::quat(glm::radians(glm::vec3(0.0f, 40.0f, 0.0f)));
        c.Scale = glm::vec3(2.0f);
    });

    TransformComponent target;
    target.Position = glm::vec3(1.0f, 2.0f, 3.0f);
    target.Rotation = glm::quat(glm::radians(glm::vec3(30.0f, 0.0f, 10.0f)));
    target.Scale = glm::vec3(1.0f, 2.0f, 3.0f);

    const Entity child = scene.CreateEntity("Child", parent);

    SECTION("Under a parent that is turned and scaled")
    {
        child.Patch<TransformComponent>([&](TransformComponent& c) { c = scene.ToLocal(child, target.GetLocalMatrix()); });
        CheckNear(child.Get<WorldTransformComponent>().Matrix, target.GetLocalMatrix());
    }

    SECTION("At the top level, where it is the matrix itself")
    {
        const Entity root = scene.CreateEntity("Root");
        CheckNear(scene.ToLocal(root, target.GetLocalMatrix()).GetLocalMatrix(), target.GetLocalMatrix());
    }

    SECTION("A matrix without scale keeps the rotation the entity has")
    {
        child.Patch<TransformComponent>([](TransformComponent& c) { c.Rotation = glm::quat(glm::radians(glm::vec3(10.0f, 20.0f, 30.0f))); });
        target.Scale = glm::vec3(0.0f);

        const TransformComponent local = scene.ToLocal(child, target.GetLocalMatrix());
        CHECK(local.Rotation == child.Get<TransformComponent>().Rotation);
        CHECK(local.Scale == glm::vec3(0.0f));
    }
}

TEST_CASE("An inactive entity also disables its children", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);

    CHECK_FALSE(child.Has<InactiveInHierarchyComponent>());

    parent.Emplace<InactiveComponent>();
    CHECK(parent.Has<InactiveInHierarchyComponent>());
    CHECK(child.Has<InactiveInHierarchyComponent>());
    CHECK_FALSE(child.Has<InactiveComponent>());
    CHECK(std::ranges::distance(scene.View<TransformComponent>(entt::exclude<InactiveInHierarchyComponent>)) == 1); // the root

    SECTION("Until it is active again")
    {
        parent.Remove<InactiveComponent>();
        CHECK_FALSE(parent.Has<InactiveInHierarchyComponent>());
        CHECK_FALSE(child.Has<InactiveInHierarchyComponent>());
    }

    SECTION("But not one that is off itself")
    {
        child.Emplace<InactiveComponent>();
        parent.Remove<InactiveComponent>();
        CHECK_FALSE(parent.Has<InactiveInHierarchyComponent>());
        CHECK(child.Has<InactiveInHierarchyComponent>());
    }

    SECTION("Or until they are moved out of it")
    {
        REQUIRE(scene.SetParent(child, scene.GetRoot()));
        CHECK(parent.Has<InactiveInHierarchyComponent>());
        CHECK_FALSE(child.Has<InactiveInHierarchyComponent>());
    }

    SECTION("Also when the tag is named with const")
    {
        parent.Remove<InactiveComponent>();
        CHECK_FALSE(child.Has<const InactiveInHierarchyComponent>());

        // Off and on again, so that the view is the first to read the change
        parent.Emplace<InactiveComponent>();
        CHECK(child.Has<InactiveInHierarchyComponent>());
        parent.Remove<InactiveComponent>();
        CHECK(std::ranges::distance(scene.View<TransformComponent>(entt::exclude<const InactiveInHierarchyComponent>)) == 3);
    }
}

TEST_CASE("A transform survives a trip through a matrix", "[scene]")
{
    TransformComponent original;
    original.Position = glm::vec3(1.0f, -2.0f, 3.0f);
    original.Scale = glm::vec3(2.0f, 3.0f, 4.0f);

    SECTION("Rotated")
    {
        original.Rotation = glm::quat(glm::radians(glm::vec3(30.0f, 45.0f, 60.0f)));
    }

    SECTION("Mirrored, which a rotation alone can't express")
    {
        original.Scale = glm::vec3(-2.0f, 3.0f, 4.0f);
    }

    TransformComponent copy;
    copy.SetFromMatrix(original.GetLocalMatrix());

    CheckNear(copy.GetLocalMatrix(), original.GetLocalMatrix());
}

TEST_CASE("A transform with no scale keeps its rotation", "[scene]")
{
    TransformComponent transform;
    transform.Rotation = glm::quat(glm::radians(glm::vec3(10.0f, 20.0f, 30.0f)));
    transform.Scale = glm::vec3(0.0f);
    const glm::quat before = transform.Rotation;

    transform.SetFromMatrix(transform.GetLocalMatrix());

    CHECK(transform.Rotation == before);
}

TEST_CASE("A raycast finds the nearest box", "[scene]")
{
    Scene scene;
    BoxFixture boxes;
    const glm::vec3 origin(0.0f, 0.0f, 10.0f);
    const glm::vec3 forward(0.0f, 0.0f, -1.0f);

    SECTION("Misses when nothing is there")
    {
        CreateBox(scene, boxes.Assets, "Aside", glm::vec3(5.0f, 0.0f, 0.0f));
        CHECK_FALSE(scene.Raycast(origin, forward, boxes.Assets));
    }

    SECTION("Doesn't hit what is behind it")
    {
        CreateBox(scene, boxes.Assets, "Behind", glm::vec3(0.0f, 0.0f, 20.0f));
        CHECK_FALSE(scene.Raycast(origin, forward, boxes.Assets));
    }

    SECTION("Picks the nearer of two")
    {
        CreateBox(scene, boxes.Assets, "Far", glm::vec3(0.0f));
        const Entity near = CreateBox(scene, boxes.Assets, "Near", glm::vec3(0.0f, 0.0f, 5.0f));
        CHECK(Hit(scene, origin, forward, boxes.Assets) == near);
    }

    SECTION("Skips inactive entities")
    {
        const Entity far = CreateBox(scene, boxes.Assets, "Far", glm::vec3(0.0f));
        const Entity near = CreateBox(scene, boxes.Assets, "Near", glm::vec3(0.0f, 0.0f, 5.0f));
        near.Emplace<InactiveComponent>();
        CHECK(Hit(scene, origin, forward, boxes.Assets) == far);
    }

    SECTION("Skips entities without a loaded mesh")
    {
        const Entity box = CreateBox(scene, boxes.Assets, "Box", glm::vec3(0.0f));
        box.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MeshAsset = {}; });
        CHECK_FALSE(scene.Raycast(origin, forward, boxes.Assets));
    }

    SECTION("Respects the transform's scale")
    {
        const Entity wide = CreateBox(scene, boxes.Assets, "Wide", glm::vec3(0.0f), glm::vec3(10.0f, 1.0f, 1.0f));
        CHECK(Hit(scene, glm::vec3(5.0f, 0.0f, 10.0f), forward, boxes.Assets) == wide);
    }

    SECTION("Prefers what is in front over a box the camera is standing in")
    {
        CreateBox(scene, boxes.Assets, "Room", glm::vec3(0.0f, 0.0f, 10.0f), glm::vec3(100.0f));
        const Entity ahead = CreateBox(scene, boxes.Assets, "Ahead", glm::vec3(0.0f, 0.0f, 5.0f));
        CHECK(Hit(scene, origin, forward, boxes.Assets) == ahead);
    }

    SECTION("Says how far it is")
    {
        const Entity box = CreateBox(scene, boxes.Assets, "Box", glm::vec3(0.0f));
        const std::optional<RaycastHit> hit = scene.Raycast(origin, forward, boxes.Assets);
        REQUIRE(hit);
        CHECK(hit->Entity.GetRaw() == box.GetRaw());

        const std::optional<MeshBounds> bounds = scene.WorldBounds(box, boxes.Assets);
        CHECK(hit->Distance == Catch::Approx(origin.z - bounds->Max.z));
    }
}

TEST_CASE("A raycast goes by the triangles of a mesh, not its box", "[scene]")
{
    Scene scene;
    TempFolder temp;
    temp.Write("triangle.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    ProjectRuntime runtime{ GetEngineResources(), RegisterEngineTypes, temp.Path() };

    const Entity entity = scene.CreateEntity("Triangle");
    entity.Emplace<MeshRendererComponent>(MeshRendererComponent{ .MeshAsset = runtime.Assets().Load<Mesh>("triangle.obj") });
    const glm::vec3 forward(0.0f, 0.0f, -1.0f);

    CHECK(Hit(scene, glm::vec3(0.25f, 0.25f, 5.0f), forward, runtime.Assets()) == entity);
    CHECK_FALSE(scene.Raycast(glm::vec3(0.75f, 0.75f, 5.0f), forward, runtime.Assets()));

    // From behind as well
    CHECK(Hit(scene, glm::vec3(0.25f, 0.25f, -5.0f), -forward, runtime.Assets()) == entity);
}

TEST_CASE("The bounds of an entity's mesh are in the world", "[scene]")
{
    Scene scene;
    BoxFixture boxes;

    const Entity box = CreateBox(scene, boxes.Assets, "Box", glm::vec3(10.0f, 0.0f, 0.0f), glm::vec3(2.0f));

    const std::optional<MeshBounds> bounds = scene.WorldBounds(box, boxes.Assets);
    REQUIRE(bounds);
    CheckNear(bounds->Min, glm::vec3(8.0f, -2.0f, -2.0f));
    CheckNear(bounds->Max, glm::vec3(12.0f, 2.0f, 2.0f));

    SECTION("An entity whose mesh is missing has none")
    {
        const Entity gone = CreateBox(scene, boxes.Assets, "Gone", glm::vec3(0.0f));
        gone.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MeshAsset = {}; });
        CHECK_FALSE(scene.WorldBounds(gone, boxes.Assets));
    }

    SECTION("An entity without a renderer has none")
    {
        CHECK_FALSE(scene.WorldBounds(scene.CreateEntity("Empty"), boxes.Assets));
    }
}

TEST_CASE("An entity can be moved among its siblings", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity a = scene.CreateEntity("A", parent);
    const Entity b = scene.CreateEntity("B", parent);
    const Entity c = scene.CreateEntity("C", parent);

    const auto order = [&] { return parent.Get<RelationshipComponent>().Children; };

    CHECK(scene.GetSiblingIndex(b) == 1);

    scene.SetSiblingIndex(c, 0);
    CHECK(order() == std::vector{ c.GetRaw(), a.GetRaw(), b.GetRaw() });
    CHECK(scene.GetSiblingIndex(a) == 1);

    SECTION("Past the end is the end")
    {
        scene.SetSiblingIndex(c, 10);
        CHECK(order() == std::vector{ a.GetRaw(), b.GetRaw(), c.GetRaw() });
    }

    SECTION("Right under the root too")
    {
        const Entity other = scene.CreateEntity("Other");
        scene.SetSiblingIndex(other, 0);
        CHECK(UnderRoot(scene)[0] == other.GetRaw());
        CHECK(scene.GetSiblingIndex(parent) == 1);
    }
}

TEST_CASE("Moving puts an entity among the children of its new parent, keeping where it is in the world", "[scene]")
{
    Scene scene;
    const Entity first = scene.CreateEntity("First");
    const Entity second = scene.CreateEntity("Second");
    second.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(10.0f, 0.0f, 0.0f); });
    second.Patch<TransformComponent>([&](TransformComponent& c) { c.Scale = glm::vec3(2.0f); });

    const Entity a = scene.CreateEntity("A", second);
    const Entity b = scene.CreateEntity("B", second);
    const Entity c = scene.CreateEntity("C", second);
    const Entity mover = scene.CreateEntity("Mover", first);
    mover.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });

    const glm::mat4 world = mover.Get<WorldTransformComponent>().Matrix;
    const auto order = [&] { return second.Get<RelationshipComponent>().Children; };

    SECTION("The index doesn't count the entity itself")
    {
        REQUIRE(scene.Move(mover, second, 1));
        CHECK(order() == std::vector{ a.GetRaw(), mover.GetRaw(), b.GetRaw(), c.GetRaw() });
        CheckNear(mover.Get<WorldTransformComponent>().Matrix, world);

        REQUIRE(scene.Move(mover, second, 3));
        CHECK(order() == std::vector{ a.GetRaw(), b.GetRaw(), c.GetRaw(), mover.GetRaw() });
    }

    SECTION("Within the same parent it reorders")
    {
        REQUIRE(scene.Move(a, second, 2));
        CHECK(order() == std::vector{ b.GetRaw(), c.GetRaw(), a.GetRaw() });
    }

    SECTION("To the top level")
    {
        REQUIRE(scene.Move(c, scene.GetRoot(), 0));
        CHECK(UnderRoot(scene)[0] == c.GetRaw());
        CHECK(UnderRoot(scene).size() == 3);
    }

    SECTION("Not into its own descendant, which moves nothing")
    {
        const Entity child = scene.CreateEntity("Child", mover);

        CHECK_FALSE(scene.Move(first, child, 0));
        CHECK(child.Get<RelationshipComponent>().Parent == mover.GetRaw());
        CHECK(scene.GetSiblingIndex(first) == 0);
    }
}

namespace
{
    // What is checked about the registry and the components' writes, which can't be written as plain calls because they must not compile
    template <typename T>
    concept CanEmplace = requires(SceneEntities& entities, entt::entity handle) { entities.Emplace<T>(handle); };

    template <typename T>
    concept CanRemove = requires(SceneEntities& entities, entt::entity handle) { entities.Remove<T>(handle); };

    template <typename T>
    concept CanPatch = requires(SceneEntities& entities, entt::entity handle) { entities.Patch<T>(handle, [](T&) {}); };

    template <typename T>
    concept CanPatchOnEntity = requires(Entity entity) { entity.Patch<T>([](T&) {}); };

    // Any write there is, on a handle, a scene or its entities
    template <typename T>
    concept WritesComponents = requires(T& handle) { handle.template Patch<TransformComponent>([](TransformComponent&) {}); } ||
        requires(T& handle) { handle.template Emplace<LightComponent>(); } || requires(T& handle) { handle.template Remove<LightComponent>(); } ||
        requires(T& handle) { handle.Patch(TypeOf<LightComponent>(), [](MutAnyPtr) {}); } ||
        requires(T& handle) { handle.Emplace(TypeOf<LightComponent>()); } || requires(T& handle) { handle.Remove(TypeOf<LightComponent>()); };

    template <typename T>
    concept WritesScene = requires(T& scene) { scene.CreateEntity("Entity"); } ||
        requires(T& scene, ConstEntity entity) { scene.DestroyEntity(entity); } ||
        requires(T& scene, ConstEntity entity) { scene.Move(entity, entity, 0); } ||
        requires(T& scene, ConstEntity entity) { scene.SetParent(entity, entity); } ||
        requires(T& scene, ConstEntity entity) { scene.SetSiblingIndex(entity, 0); } ||
        requires(T& scene) { { scene.Entities() } -> std::same_as<SceneEntities&>; };

    template <typename T>
    concept HasRegistry = requires(T& scene) { scene.GetRegistry(); };

    template <typename T>
    concept CanGetTag = requires(const SceneEntities& entities, entt::entity handle) { entities.Get<T>(handle); };

    template <typename T>
    concept SetsSettings = requires(T& scene) { scene.SetSettings(SceneSettings{}); };

    template <typename T>
    concept WritesSettings = requires(T& scene) { scene.Environment.Ambient = Color{}; };
}

TEST_CASE("Components are read as const and written only through the scene's own writes", "[scene]")
{
    static_assert(std::is_same_v<decltype(std::declval<Entity>().Get<TransformComponent>()), const TransformComponent&>);
    static_assert(std::is_same_v<decltype(std::declval<Entity>().TryGet<TransformComponent>()), const TransformComponent*>);
    static_assert(std::is_same_v<decltype(std::declval<const SceneEntities&>().Get<TransformComponent>(entt::entity{})), const TransformComponent&>);

    // The registry is private
    static_assert(!HasRegistry<SceneEntities>);
    static_assert(!HasRegistry<Scene>);
    static_assert(!HasRegistry<Entity>);

    // The settings are read as const and set as a whole
    static_assert(SetsSettings<Scene> && !SetsSettings<const Scene>);
    static_assert(!WritesSettings<Scene>);
    static_assert(std::is_same_v<decltype(std::declval<const Scene&>().GetSettings()), const SceneSettings&>);

    // What the scene keeps for itself isn't written as a component: the id, the hierarchy and the links of instances
    static_assert(CanPatch<TransformComponent> && CanEmplace<LightComponent> && CanRemove<LightComponent>);
    static_assert(!CanPatch<IdComponent> && !CanEmplace<IdComponent> && !CanRemove<IdComponent>);
    static_assert(!CanPatch<RelationshipComponent> && !CanEmplace<RelationshipComponent> && !CanRemove<RelationshipComponent>);
    static_assert(!CanPatch<SceneInstanceComponent> && !CanEmplace<SceneInstanceComponent> && !CanRemove<SceneInstanceComponent>);
    static_assert(!CanEmplace<InstancedComponent> && !CanRemove<InstancedComponent>);
    static_assert(CanPatchOnEntity<TransformComponent> && !CanPatchOnEntity<IdComponent>);

    // Nor what it works out, which can still be read
    static_assert(!CanPatch<WorldTransformComponent> && !CanEmplace<WorldTransformComponent> && !CanRemove<WorldTransformComponent>);
    static_assert(!CanEmplace<InactiveInHierarchyComponent> && !CanRemove<InactiveInHierarchyComponent>);
    static_assert(std::is_same_v<decltype(std::declval<Entity>().Get<WorldTransformComponent>()), const WorldTransformComponent&>);

    // Nor is the value of a field, which is described too
    static_assert(!CanPatch<float> && !CanEmplace<float> && !CanPatchOnEntity<float>);

    // A tag has no value to give or to patch: it is added and removed
    static_assert(CanEmplace<InactiveComponent> && CanRemove<InactiveComponent>);
    static_assert(!CanPatch<InactiveComponent> && !CanPatchOnEntity<InactiveComponent>);
    static_assert(!CanGetTag<InactiveComponent>);

    // What a view gives is const too
    SceneEntities entities;
    entities.Create("Thing", EntityID::Generate(), entities.GetRoot());

    for (const auto [handle, transform] : entities.View<TransformComponent>().each())
        static_assert(std::is_const_v<std::remove_reference_t<decltype(transform)>>);
}

TEST_CASE("A const scene gives entities that can only be read", "[scene]")
{
    static_assert(std::is_convertible_v<Entity, ConstEntity> && !std::is_constructible_v<Entity, ConstEntity>);

    static_assert(WritesComponents<Entity> && !WritesComponents<ConstEntity>);
    static_assert(WritesScene<Scene> && !WritesScene<const Scene>);

    // Nor do the entities behind a handle give a way around it
    static_assert(std::is_same_v<decltype(std::declval<ConstEntity>().GetEntities()), const SceneEntities*>);

    static_assert(std::is_same_v<decltype(std::declval<const Scene&>().FindEntity(EntityID{})), ConstEntity>);
    static_assert(std::is_same_v<decltype(std::declval<const Scene&>().GetEntity(entt::entity{})), ConstEntity>);
    static_assert(std::is_same_v<decltype(FindMainCamera(std::declval<const Scene&>(), CameraID{})), ConstEntity>);
    static_assert(std::is_same_v<decltype(FindMainCamera(std::declval<Scene&>(), CameraID{})), Entity>);

    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);
    parent.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position = glm::vec3(1.0f, 2.0f, 3.0f); });

    const Scene& reading = scene;
    const ConstEntity found = reading.FindEntity(child.Get<IdComponent>().Id);

    REQUIRE(found);
    CHECK(found == child);
    CHECK_FALSE(found == parent);
    CHECK(found.Get<NameComponent>().Name == "Child");
    CHECK(reading.GetSiblingIndex(parent) == 0);
    CHECK(glm::vec3(found.Get<WorldTransformComponent>().Matrix[3]) == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK_FALSE(reading.FindEntity(EntityID::Generate()));

    // It says which entity is meant, to a scene that can be changed
    scene.DestroyEntity(found);
    CHECK_FALSE(found);
    CHECK_FALSE(child);
}

TEST_CASE("Patch runs the callback and announces the change every time", "[scene]")
{
    Scene scene;
    const Entity entity = scene.CreateEntity("Entity");

    s_updates = 0;
    SceneInternal::Registry(scene.Entities()).on_update<TransformComponent>().connect<&CountUpdate>();

    entity.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position = glm::vec3(1.0f, 2.0f, 3.0f); });
    CHECK(s_updates == 1);
    CHECK(entity.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));

    // Even a callback that changes nothing is a write, which is why callers only patch for a real change
    entity.Patch<TransformComponent>([](TransformComponent&) {});
    CHECK(s_updates == 2);
}

TEST_CASE("Components are added and removed, typed and by their type's TypeInfo", "[scene]")
{
    Scene scene;
    const Entity entity = scene.CreateEntity("Entity");

    entity.Emplace<LightComponent>(LightComponent{ .Intensity = 4.0f });
    CHECK(entity.Has<LightComponent>());
    CHECK(entity.Get<LightComponent>().Intensity == 4.0f);

    entity.Remove<LightComponent>();
    CHECK_FALSE(entity.Has<LightComponent>());

    const TypeInfo& camera = TypeOf<CameraComponent>();

    CHECK_FALSE(entity.Has(camera));
    CHECK_FALSE(entity.Find(camera));

    entity.Emplace(camera);
    CHECK(entity.Has(camera));
    REQUIRE(entity.Find(camera));
    CHECK(entity.Find(camera).TryAs<CameraComponent>() == entity.TryGet<CameraComponent>());

    entity.Patch(camera, [](MutAnyPtr component) { component.As<CameraComponent>().FieldOfViewDegrees = 90.0f; });
    CHECK(entity.Get<CameraComponent>().FieldOfViewDegrees == 90.0f);

    // A copy to another entity of the same entities replaces what it has
    const Entity other = scene.CreateEntity("Other");
    other.Emplace<CameraComponent>(CameraComponent{ .FieldOfViewDegrees = 10.0f });

    scene.Entities().CopyComponent(camera, scene.Entities(), entity.GetRaw(), other.GetRaw());
    CHECK(other.Get<CameraComponent>().FieldOfViewDegrees == 90.0f);

    // Nothing, if the source has none
    entity.Remove(camera);
    scene.Entities().CopyComponent(camera, scene.Entities(), entity.GetRaw(), other.GetRaw());
    CHECK(other.Get<CameraComponent>().FieldOfViewDegrees == 90.0f);

    // A tag is a component without a value, added and removed like the rest
    entity.Emplace<InactiveComponent>();
    CHECK(entity.Has<InactiveComponent>());
    entity.Remove<InactiveComponent>();
    CHECK_FALSE(entity.Has<InactiveComponent>());
}

TEST_CASE("The settings are set as a whole", "[scene]")
{
    Scene scene;
    CHECK(scene.GetSettings() == SceneSettings{});

    scene.SetSettings({ .Environment = { .Exposure = 7.0f } });
    CHECK(scene.GetSettings().Environment.Exposure == 7.0f);
}

TEST_CASE("Reading a world transform doesn't announce a change of the transform", "[scene]")
{
    Scene scene;
    const Entity entity = scene.CreateEntity("Entity");
    entity.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position = glm::vec3(1.0f, 0.0f, 0.0f); });

    s_updates = 0;
    SceneInternal::Registry(scene.Entities()).on_update<TransformComponent>().connect<&CountUpdate>();

    CHECK(WorldPosition(entity).x == 1.0f);
    CHECK(s_updates == 0);
}

namespace
{
    // Notes what it is told of the entities, and where each was at that moment
    struct EntityNotes
    {
        const SceneEntities& Entities;
        std::vector<std::pair<std::string, entt::entity>> Told = {};
        std::vector<entt::entity> Parents = {};

        void OnAdded(entt::entity entity) { Note("added", entity); }
        void OnChanged(entt::entity entity) { Note("moved", entity); }
        void OnRemoved(entt::entity entity) { Note("removed", entity); }

        void Note(std::string what, entt::entity entity)
        {
            Told.emplace_back(std::move(what), entity);
            Parents.push_back(Entities.Get<RelationshipComponent>(entity).Parent);
        }
    };
}

TEST_CASE("What follows the entities hears of each one made, moved and destroyed once, and where it is", "[scene]")
{
    Scene scene;
    const entt::entity root = scene.GetRoot().GetRaw();
    EntityNotes notes{ scene.Entities() };
    scene.Entities().Follow<RelationshipComponent>(notes);

    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child");
    scene.SetParent(child, parent);
    scene.DestroyEntity(parent);

    using Note = std::pair<std::string, entt::entity>;
    const entt::entity above = parent.GetRaw();
    const entt::entity under = child.GetRaw();
    CHECK(notes.Told == std::vector<Note>{ { "added", above }, { "added", under }, { "moved", under }, { "removed", under }, { "removed", above } });
    CHECK(notes.Parents == std::vector{ root, root, above, above, root });

    scene.Entities().Unfollow<RelationshipComponent>(notes);
    scene.CreateEntity("Unheard");
    CHECK(notes.Told.size() == 5);
}

TEST_CASE("A collider's dimensions take the scale the way physics does", "[scene]")
{
    const glm::vec3 scale(2.0f, -3.0f, 4.0f);
    ColliderComponent collider{ .Shape = { .Size = glm::vec3(2.0f), .Radius = 0.5f, .Height = 3.0f } };

    CHECK(DimensionsOf(collider.Shape, scale).HalfExtents == glm::vec3(2.0f, 3.0f, 4.0f));

    collider.Shape.Type = ColliderShape::Sphere;
    CHECK(DimensionsOf(collider.Shape, scale).Radius == 2.0f);

    collider.Shape.Type = ColliderShape::Capsule;
    CHECK(DimensionsOf(collider.Shape, scale).Radius == 2.0f);
    CHECK(DimensionsOf(collider.Shape, scale).HalfCylinder == 2.5f);

    // One too short for its ends is a sphere
    collider.Shape.Height = 1.0f;
    CHECK(DimensionsOf(collider.Shape, scale).HalfCylinder == 0.0f);
}
