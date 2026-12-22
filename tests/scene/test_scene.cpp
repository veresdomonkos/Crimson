#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <filesystem>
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
#include <crimson/scene/entity.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/scene_camera.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/scene/scene_observer.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "scene_internal.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::TempFolder;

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
    // The mesh of the boxes: a box from -1 to 1 that raycasts can hit, with no GPU behind it
    constexpr std::string_view kBoxObj = "v -1 -1 -1\nv 1 -1 -1\nv 1 1 1\nf 1 2 3\n";

    struct BoxFixture
    {
        TempFolder Temp;
        std::filesystem::path BoxFile = Temp.Write("box.obj", kBoxObj); // before the manager, for it to find the file
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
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
    REQUIRE(scene.GetRoots().size() == 1);
    CHECK(scene.GetRoots()[0] == entity.GetRaw());
}

TEST_CASE("An entity made without a name has none, as a runtime spawn has", "[scene]")
{
    Scene scene;
    const EntityID id = EntityID::Generate();
    const Entity entity = scene.Entities().Create(id, Entity{});

    CHECK(entity.Get<IdComponent>().Id == id);
    CHECK(entity.Has<TransformComponent>());
    CHECK(entity.Has<RelationshipComponent>());
    CHECK_FALSE(entity.Has<NameComponent>());
    CHECK_FALSE(entity.Has<InactiveComponent>());
    CHECK(DisplayName(entity) == "Unnamed");

    // Found by its id like any other
    CHECK(scene.FindEntity(id) == entity);

    const Entity named = scene.CreateEntity("Thing");
    CHECK(DisplayName(named) == "Thing");
}

TEST_CASE("A default entity is invalid", "[scene]")
{
    CHECK_FALSE(Entity{});
}

TEST_CASE("A child isn't a root and its parent lists it", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);

    CHECK(scene.GetRoots().size() == 1);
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
    REQUIRE(scene.GetRoots().size() == 1);
    CHECK(scene.GetRoots()[0] == keep.GetRaw());

    SECTION("Destroying it again does nothing")
    {
        scene.DestroyEntity(root);
        CHECK(keep);
    }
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

    CHECK((a.Get<RelationshipComponent>().Parent == entt::null));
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
    CHECK(scene.GetRoots().size() == 1);
}

TEST_CASE("Nothing goes under a parent that is gone", "[scene]")
{
    Scene scene;
    const Entity a = scene.CreateEntity("A");
    const Entity p = scene.CreateEntity("P");
    a.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });

    scene.DestroyEntity(p);

    CHECK_FALSE(scene.SetParent(a, p));
    CHECK((a.Get<RelationshipComponent>().Parent == entt::null));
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
    CHECK((c.Get<RelationshipComponent>().Parent == entt::null));
}

TEST_CASE("Reparenting keeps the entity where it is in the world", "[scene]")
{
    Scene scene;

    const Entity parent = scene.CreateEntity("Parent");
    parent.Patch<TransformComponent>([&](TransformComponent& parentTransform)
    {
        parentTransform.Position = glm::vec3(10.0f, 0.0f, 0.0f);
        parentTransform.RotationDegrees = glm::vec3(0.0f, 40.0f, 0.0f);
        parentTransform.Scale = glm::vec3(2.0f);
    });

    const Entity entity = scene.CreateEntity("Entity");
    entity.Patch<TransformComponent>([&](TransformComponent& transform)
    {
        transform.Position = glm::vec3(1.0f, 2.0f, 3.0f);
        transform.RotationDegrees = glm::vec3(30.0f, 0.0f, 0.0f);
    });

    const glm::mat4 before = scene.ComputeWorldMatrix(entity);

    REQUIRE(scene.SetParent(entity, parent));
    CHECK(entity.Get<RelationshipComponent>().Parent == parent.GetRaw());
    CheckNear(scene.ComputeWorldMatrix(entity), before);

    SECTION("And when becoming a root again")
    {
        REQUIRE(scene.SetParent(entity, Entity{}));
        CHECK((entity.Get<RelationshipComponent>().Parent == entt::null));
        CHECK(scene.GetRoots().size() == 2);
        CheckNear(scene.ComputeWorldMatrix(entity), before);
    }
}

// Converting to angles at gimbal lock loses precision in float, about 0.02 degrees. This pins that it stays that small.
TEST_CASE("Reparenting under a parent turned exactly 90 degrees stays close", "[scene]")
{
    Scene scene;

    const Entity parent = scene.CreateEntity("Parent");
    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.RotationDegrees = glm::vec3(0.0f, 90.0f, 0.0f); });

    const Entity entity = scene.CreateEntity("Entity");
    entity.Patch<TransformComponent>([&](TransformComponent& c) { c.RotationDegrees = glm::vec3(30.0f, 0.0f, 0.0f); });

    const glm::mat4 before = scene.ComputeWorldMatrix(entity);

    REQUIRE(scene.SetParent(entity, parent));
    CheckNear(scene.ComputeWorldMatrix(entity), before, 0.001f);
}

TEST_CASE("World transforms combine the parents", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);

    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Scale = glm::vec3(2.0f); });
    child.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(0.0f, 3.0f, 0.0f); });

    scene.UpdateWorldTransforms();

    CheckNear(glm::vec3(child.Get<TransformComponent>().World[3]), glm::vec3(1.0f, 6.0f, 0.0f));
    CheckNear(child.Get<TransformComponent>().World, scene.ComputeWorldMatrix(child));
}

TEST_CASE("An inactive entity also disables its children", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);

    parent.Emplace<InactiveComponent>();
    scene.UpdateWorldTransforms();

    CHECK_FALSE(parent.Get<TransformComponent>().ActiveInHierarchy);
    CHECK_FALSE(child.Get<TransformComponent>().ActiveInHierarchy);
    CHECK_FALSE(child.Has<InactiveComponent>());

    parent.Remove<InactiveComponent>();
    scene.UpdateWorldTransforms();

    CHECK(child.Get<TransformComponent>().ActiveInHierarchy);
}

TEST_CASE("A transform survives a trip through a matrix", "[scene]")
{
    TransformComponent original;
    original.Position = glm::vec3(1.0f, -2.0f, 3.0f);
    original.Scale = glm::vec3(2.0f, 3.0f, 4.0f);

    SECTION("Rotated")
    {
        original.RotationDegrees = glm::vec3(30.0f, 45.0f, 60.0f);
    }

    SECTION("Mirrored, which a rotation alone can't express")
    {
        original.Scale = glm::vec3(-2.0f, 3.0f, 4.0f);
    }

    TransformComponent copy;
    copy.SetFromMatrix(original.GetLocalMatrix());

    CheckNear(copy.GetLocalMatrix(), original.GetLocalMatrix());
}

TEST_CASE("The stored angles don't jump when the rotation stays the same", "[scene]")
{
    // These angles would come back as different ones for the same rotation, which makes a gizmo's values jump
    TransformComponent transform;
    transform.RotationDegrees = glm::vec3(170.0f, 80.0f, -120.0f);
    const glm::vec3 before = transform.RotationDegrees;

    transform.SetFromMatrix(transform.GetLocalMatrix());

    CHECK(transform.RotationDegrees == before);
}

TEST_CASE("A transform with no scale keeps its rotation", "[scene]")
{
    TransformComponent transform;
    transform.RotationDegrees = glm::vec3(10.0f, 20.0f, 30.0f);
    transform.Scale = glm::vec3(0.0f);
    const glm::vec3 before = transform.RotationDegrees;

    transform.SetFromMatrix(transform.GetLocalMatrix());

    CHECK(transform.RotationDegrees == before);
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
        scene.UpdateWorldTransforms();
        CHECK_FALSE(scene.Raycast(origin, forward, boxes.Assets));
    }

    SECTION("Doesn't hit what is behind it")
    {
        CreateBox(scene, boxes.Assets, "Behind", glm::vec3(0.0f, 0.0f, 20.0f));
        scene.UpdateWorldTransforms();
        CHECK_FALSE(scene.Raycast(origin, forward, boxes.Assets));
    }

    SECTION("Picks the nearer of two")
    {
        CreateBox(scene, boxes.Assets, "Far", glm::vec3(0.0f));
        const Entity near = CreateBox(scene, boxes.Assets, "Near", glm::vec3(0.0f, 0.0f, 5.0f));
        scene.UpdateWorldTransforms();
        CHECK(scene.Raycast(origin, forward, boxes.Assets) == near);
    }

    SECTION("Skips inactive entities")
    {
        const Entity far = CreateBox(scene, boxes.Assets, "Far", glm::vec3(0.0f));
        const Entity near = CreateBox(scene, boxes.Assets, "Near", glm::vec3(0.0f, 0.0f, 5.0f));
        near.Emplace<InactiveComponent>();
        scene.UpdateWorldTransforms();
        CHECK(scene.Raycast(origin, forward, boxes.Assets) == far);
    }

    SECTION("Skips entities without a loaded mesh")
    {
        const Entity box = CreateBox(scene, boxes.Assets, "Box", glm::vec3(0.0f));
        box.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MeshAsset = {}; });
        scene.UpdateWorldTransforms();
        CHECK_FALSE(scene.Raycast(origin, forward, boxes.Assets));
    }

    SECTION("Respects the transform's scale")
    {
        const Entity wide = CreateBox(scene, boxes.Assets, "Wide", glm::vec3(0.0f), glm::vec3(10.0f, 1.0f, 1.0f));
        scene.UpdateWorldTransforms();
        CHECK(scene.Raycast(glm::vec3(5.0f, 0.0f, 10.0f), forward, boxes.Assets) == wide);
    }

    SECTION("Prefers what is in front over a box the camera is standing in")
    {
        CreateBox(scene, boxes.Assets, "Room", glm::vec3(0.0f, 0.0f, 10.0f), glm::vec3(100.0f));
        const Entity ahead = CreateBox(scene, boxes.Assets, "Ahead", glm::vec3(0.0f, 0.0f, 5.0f));
        scene.UpdateWorldTransforms();
        CHECK(scene.Raycast(origin, forward, boxes.Assets) == ahead);
    }
}

TEST_CASE("The bounds of an entity's mesh are in the world", "[scene]")
{
    Scene scene;
    BoxFixture boxes;

    const Entity box = CreateBox(scene, boxes.Assets, "Box", glm::vec3(10.0f, 0.0f, 0.0f), glm::vec3(2.0f));
    scene.UpdateWorldTransforms();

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

    SECTION("Roots too")
    {
        const Entity other = scene.CreateEntity("Other");
        scene.SetSiblingIndex(other, 0);
        CHECK(scene.GetRoots()[0] == other.GetRaw());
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

    const glm::mat4 world = scene.ComputeWorldMatrix(mover);
    const auto order = [&] { return second.Get<RelationshipComponent>().Children; };

    SECTION("The index doesn't count the entity itself")
    {
        REQUIRE(scene.Move(mover, second, 1));
        CHECK(order() == std::vector{ a.GetRaw(), mover.GetRaw(), b.GetRaw(), c.GetRaw() });
        CheckNear(scene.ComputeWorldMatrix(mover), world);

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
        REQUIRE(scene.Move(c, Entity{}, 0));
        CHECK(scene.GetRoots()[0] == c.GetRaw());
        CHECK(scene.GetRoots().size() == 3);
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
    concept PatchesSettings = requires(T& scene) { scene.PatchSettings([](SceneSettings& settings) { settings.Environment.Ambient = Color{}; }); };

    template <typename T>
    concept WritesSettings = requires(T& scene) { scene.Environment.Ambient = Color{}; };

    int s_updates = 0;

    void CountUpdate(entt::registry&, entt::entity)
    {
        ++s_updates;
    }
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

    // The settings are read as const and written through PatchSettings
    static_assert(PatchesSettings<Scene>);
    static_assert(!WritesSettings<Scene>);
    static_assert(std::is_same_v<decltype(std::declval<const Scene&>().GetSettings()), const SceneSettings&>);

    // What the scene keeps for itself isn't written as a component: the id, the hierarchy and the links of instances
    static_assert(CanPatch<TransformComponent> && CanEmplace<LightComponent> && CanRemove<LightComponent>);
    static_assert(!CanPatch<IdComponent> && !CanEmplace<IdComponent> && !CanRemove<IdComponent>);
    static_assert(!CanPatch<RelationshipComponent> && !CanEmplace<RelationshipComponent> && !CanRemove<RelationshipComponent>);
    static_assert(!CanPatch<SceneInstanceComponent> && !CanEmplace<SceneInstanceComponent> && !CanRemove<SceneInstanceComponent>);
    static_assert(!CanEmplace<InstancedComponent> && !CanRemove<InstancedComponent>);
    static_assert(CanPatchOnEntity<TransformComponent> && !CanPatchOnEntity<IdComponent>);

    // Nor is the value of a field, which is described too
    static_assert(!CanPatch<float> && !CanEmplace<float> && !CanPatchOnEntity<float>);

    // A tag has no value to give or to patch: it is added and removed
    static_assert(CanEmplace<InactiveComponent> && CanRemove<InactiveComponent>);
    static_assert(!CanPatch<InactiveComponent> && !CanPatchOnEntity<InactiveComponent>);
    static_assert(!CanGetTag<InactiveComponent>);

    // What a view gives is const too
    SceneEntities entities;
    entities.Create("Thing", EntityID::Generate(), Entity{});

    for (const auto [handle, transform] : entities.View<TransformComponent>().each())
        static_assert(std::is_const_v<std::remove_reference_t<decltype(transform)>>);
}

TEST_CASE("A const scene gives entities that can only be read", "[scene]")
{
    static_assert(std::is_convertible_v<Entity, ConstEntity> && !std::is_constructible_v<Entity, ConstEntity>);

    static_assert(WritesComponents<Entity> && !WritesComponents<ConstEntity>);
    static_assert(WritesScene<Scene> && !WritesScene<const Scene>);
    static_assert(!PatchesSettings<const Scene>);

    // Nor do the entities behind a handle give a way around it
    static_assert(std::is_same_v<decltype(std::declval<ConstEntity>().GetEntities()), const SceneEntities*>);

    static_assert(std::is_same_v<decltype(std::declval<const Scene&>().FindEntity(EntityID{})), ConstEntity>);
    static_assert(std::is_same_v<decltype(std::declval<const Scene&>().GetEntity(entt::entity{})), ConstEntity>);
    static_assert(std::is_same_v<decltype(FindMainCamera(std::declval<const Scene&>(), EntityID{})), ConstEntity>);
    static_assert(std::is_same_v<decltype(FindMainCamera(std::declval<Scene&>(), EntityID{})), Entity>);

    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);
    parent.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position = glm::vec3(1.0f, 2.0f, 3.0f); });

    const Scene& reading = scene;
    const ConstEntity found = reading.FindEntity(child.Get<IdComponent>().Id);

    REQUIRE(found);
    CHECK(found == child);
    CHECK_FALSE(found == parent);
    CHECK(DisplayName(found) == "Child");
    CHECK(reading.GetSiblingIndex(parent) == 0);
    CHECK(glm::vec3(reading.ComputeWorldMatrix(found)[3]) == glm::vec3(1.0f, 2.0f, 3.0f));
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

TEST_CASE("The settings change through PatchSettings", "[scene]")
{
    Scene scene;
    CHECK(scene.GetSettings() == SceneSettings{});

    scene.PatchSettings([](SceneSettings& settings) { settings.Environment.Exposure = 7.0f; });
    CHECK(scene.GetSettings().Environment.Exposure == 7.0f);
}

TEST_CASE("An edit made on a copy is one write, and only when it changed something", "[scene]")
{
    Scene scene;
    const Entity entity = scene.CreateEntity("Entity");
    const TypeInfo& transform = TypeOf<TransformComponent>();

    s_updates = 0;
    SceneInternal::Registry(scene.Entities()).on_update<TransformComponent>().connect<&CountUpdate>();

    // A frame that draws a widget and changes nothing writes nothing
    CHECK_FALSE(PatchIfChanged(entity, transform, [](MutAnyPtr component) { component.As<TransformComponent>().Position = glm::vec3(0.0f); }));
    CHECK(s_updates == 0);

    CHECK(PatchIfChanged(entity, transform, [](MutAnyPtr component) { component.As<TransformComponent>().Position = glm::vec3(5.0f, 0.0f, 0.0f); }));
    CHECK(s_updates == 1);
    CHECK(entity.Get<TransformComponent>().Position == glm::vec3(5.0f, 0.0f, 0.0f));

    // Changing it and changing it back is no change either
    CHECK_FALSE(PatchIfChanged(entity, transform, [](MutAnyPtr component)
    {
        TransformComponent& value = component.As<TransformComponent>();
        value.Position = glm::vec3(9.0f);
        value.Position = glm::vec3(5.0f, 0.0f, 0.0f);
    }));
    CHECK(s_updates == 1);
}

TEST_CASE("The world transforms are worked out without being a write the editor sees", "[scene]")
{
    Scene scene;
    const Entity entity = scene.CreateEntity("Entity");
    entity.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position = glm::vec3(1.0f, 0.0f, 0.0f); });

    s_updates = 0;
    SceneInternal::Registry(scene.Entities()).on_update<TransformComponent>().connect<&CountUpdate>();

    scene.UpdateWorldTransforms();

    CHECK(s_updates == 0);
    CHECK(entity.Get<TransformComponent>().World[3].x == 1.0f);
}

namespace
{
    // Writes down what the scene tells, in order, with what it could read of the entity at the call
    class RecordingObserver final : public SceneObserver
    {
    public:
        std::vector<std::string> Events;

        // What the entity's light said at the last call about it, to know the write wasn't made yet
        std::optional<float> LightAtCall;

        // Whether the entity was alive, and how many entities were under it, at the last destroy
        bool AliveAtDestroy = false;
        size_t ChildrenAtDestroy = 0;

        void BeforeComponentWrite(Entity entity, const TypeInfo& component) override
        {
            Events.push_back("component " + component.Id + " " + std::string(DisplayName(entity)));

            if (const auto* light = entity.TryGet<LightComponent>())
                LightAtCall = light->Intensity;
        }

        void BeforePlaceWrite(Entity entity) override { Events.push_back("place " + std::string(DisplayName(entity))); }
        void AfterCreate(Entity entity) override { Events.push_back("create " + std::string(DisplayName(entity))); }

        void BeforeDestroy(Entity entity) override
        {
            Events.push_back("destroy " + std::string(DisplayName(entity)));
            AliveAtDestroy = static_cast<bool>(entity);
            ChildrenAtDestroy = entity.Get<RelationshipComponent>().Children.size();
        }

        void BeforeSettingsWrite() override { Events.push_back("settings"); }

        // What was told since the last call
        std::vector<std::string> Take() { return std::exchange(Events, {}); }
    };

    using Told = std::vector<std::string>;

    std::string Component(const TypeInfo& type, std::string_view name)
    {
        return "component " + type.Id + " " + std::string(name);
    }
}

TEST_CASE("Each write to a component is told once, before it is made", "[scene observer]")
{
    Scene scene;
    const Entity lamp = scene.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });

    RecordingObserver observer;
    scene.SetObserver(&observer);

    SECTION("Typed")
    {
        lamp.Patch<LightComponent>([&](LightComponent& c) { c.Intensity = 5.0f; });
        CHECK(observer.Take() == Told{ Component(TypeOf<LightComponent>(), "Lamp") });
        CHECK(observer.LightAtCall == 2.0f);

        lamp.Emplace<CameraComponent>();
        CHECK(observer.Take() == Told{ Component(TypeOf<CameraComponent>(), "Lamp") });

        lamp.Remove<CameraComponent>();
        CHECK(observer.Take() == Told{ Component(TypeOf<CameraComponent>(), "Lamp") });
    }

    SECTION("The name and the tag are components like the others")
    {
        lamp.Patch<NameComponent>([&](NameComponent& c) { c.Name = "Bulb"; });
        CHECK(observer.Take() == Told{ Component(TypeOf<NameComponent>(), "Lamp") });

        lamp.Emplace<InactiveComponent>();
        CHECK(observer.Take() == Told{ Component(TypeOf<InactiveComponent>(), "Bulb") });

        lamp.Remove<InactiveComponent>();
        CHECK(observer.Take() == Told{ Component(TypeOf<InactiveComponent>(), "Bulb") });
    }

    SECTION("By the type's TypeInfo")
    {
        const TypeInfo& camera = TypeOf<CameraComponent>();

        lamp.Emplace(camera);
        CHECK(observer.Take() == Told{ Component(camera, "Lamp") });

        lamp.Patch(camera, [](MutAnyPtr component) { component.As<CameraComponent>().NearClip = 0.5f; });
        CHECK(observer.Take() == Told{ Component(camera, "Lamp") });

        lamp.Remove(camera);
        CHECK(observer.Take() == Told{ Component(camera, "Lamp") });
    }

    SECTION("A copy tells of the entity it is copied onto")
    {
        const Entity other = scene.CreateEntity("Other");
        observer.Take();

        scene.Entities().CopyComponent(TypeOf<LightComponent>(), scene.Entities(), lamp.GetRaw(), other.GetRaw());
        CHECK(observer.Take() == Told{ Component(TypeOf<LightComponent>(), "Other") });
    }

    SECTION("A runtime component")
    {
        BoxFixture fixture;
        const TypeInfo* health = crimson::tests::RegisterScriptComponent(fixture.Runtime.Types(), "health", "Health", { { "max", "Max", int32_t{ 3 } } });
        REQUIRE(health);

        lamp.Emplace(*health);
        CHECK(observer.Take() == Told{ Component(*health, "Lamp") });

        lamp.Patch(*health, [](MutAnyPtr) {});
        CHECK(observer.Take() == Told{ Component(*health, "Lamp") });

        lamp.Remove(*health);
        CHECK(observer.Take() == Told{ Component(*health, "Lamp") });
    }
}

TEST_CASE("Creating and destroying are told, the destroy while the entity lives", "[scene observer]")
{
    Scene scene;

    RecordingObserver observer;
    scene.SetObserver(&observer);

    const Entity parent = scene.CreateEntity("Parent");
    CHECK(observer.Take() == Told{ "create Parent" });

    const Entity child = scene.CreateEntity("Child", parent);
    scene.Entities().Create(EntityID::Generate(), Entity{});
    CHECK(observer.Take() == Told{ "create Child", "create Unnamed" });

    SECTION("Destroying is told once, for the root of what goes")
    {
        scene.DestroyEntity(parent);

        CHECK(observer.Take() == Told{ "destroy Parent" });
        CHECK(observer.AliveAtDestroy);
        CHECK(observer.ChildrenAtDestroy == 1);
        CHECK_FALSE(child);
    }

    SECTION("Clearing is told for each root")
    {
        scene.Clear();
        CHECK(observer.Take() == Told{ "destroy Parent", "destroy Unnamed" });
    }

    SECTION("An entity that isn't there is nothing to tell")
    {
        scene.DestroyEntity(Entity{});
        CHECK(observer.Take().empty());
    }
}

TEST_CASE("Changing where an entity is is told only when it changes", "[scene observer]")
{
    Scene scene;
    const Entity first = scene.CreateEntity("First");
    const Entity second = scene.CreateEntity("Second");
    const Entity inner = scene.CreateEntity("Inner", first);
    const Entity other = scene.CreateEntity("Other", first);

    RecordingObserver observer;
    scene.SetObserver(&observer);

    const std::string transform = Component(TypeOf<TransformComponent>(), "Second");

    SECTION("A new parent is a place, and the transform that keeps it where it is")
    {
        REQUIRE(scene.SetParent(second, first));
        CHECK(observer.Take() == Told{ "place Second", transform });

        REQUIRE(scene.SetParent(second, {}));
        CHECK(observer.Take() == Told{ "place Second", transform });
    }

    SECTION("The same parent, and one that is refused, are nothing")
    {
        REQUIRE(scene.SetParent(second, {}));
        CHECK_FALSE(scene.SetParent(first, inner));
        CHECK_FALSE(scene.SetParent(first, first));
        CHECK_FALSE(scene.SetParent(Entity{}, first));
        CHECK(observer.Take().empty());
    }

    SECTION("Another index is a place")
    {
        scene.SetSiblingIndex(second, 0);
        CHECK(observer.Take() == Told{ "place Second" });

        // Where it is already isn't a move, and past the end is the last place
        scene.SetSiblingIndex(second, 0);
        CHECK(observer.Take().empty());

        scene.SetSiblingIndex(second, 10);
        CHECK(observer.Take() == Told{ "place Second" });

        scene.SetSiblingIndex(second, 10);
        CHECK(observer.Take().empty());
    }

    SECTION("A move tells of its place once, and of the transform when the parent is another")
    {
        REQUIRE(scene.Move(second, first, 1));
        CHECK(observer.Take() == Told{ "place Second", transform });

        // Among its siblings only
        REQUIRE(scene.Move(second, first, 0));
        CHECK(observer.Take() == Told{ "place Second" });

        REQUIRE(scene.Move(second, first, 0));
        CHECK(observer.Take().empty());

        CHECK_FALSE(scene.Move(first, other, 0));
        CHECK(observer.Take().empty());
    }
}

TEST_CASE("The settings are told before they change", "[scene observer]")
{
    Scene scene;

    RecordingObserver observer;
    scene.SetObserver(&observer);

    scene.PatchSettings([](SceneSettings& settings)
    {
        settings.Environment.Exposure = 3.0f;
    });

    CHECK(observer.Take() == Told{ "settings" });
    CHECK(scene.GetSettings().Environment.Exposure == 3.0f);
}

TEST_CASE("Reads, what the engine works out, and a scene with no observer tell nothing", "[scene observer]")
{
    TempFolder temp;
    temp.Write("crate.scene", R"({ "version": 1, "entities": [ { "name": "Lid", "children": [ { "name": "Knob" } ] } ] })");
    ProjectRuntime runtime(GetEngineResources(), temp.Path());
    AssetManager& assets = runtime.Assets();

    const SceneID crate = assets.Load<SceneAsset>("crate.scene");
    REQUIRE(crate);

    Scene scene;
    const Entity lamp = scene.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>();

    RecordingObserver observer;
    scene.SetObserver(&observer);

    SECTION("Reading")
    {
        CHECK(lamp.Get<LightComponent>().Intensity > 0.0f);
        CHECK(lamp.Has<TransformComponent>());
        CHECK(lamp.Find(TypeOf<LightComponent>()));
        CHECK(scene.FindEntity(lamp.Get<IdComponent>().Id));
        CHECK(scene.ComputeWorldMatrix(lamp) == glm::mat4(1.0f));

        for (const auto [handle, light] : scene.View<LightComponent>().each())
            CHECK(light.Intensity > 0.0f);

        CHECK(observer.Take().empty());
    }

    SECTION("The world transforms")
    {
        scene.UpdateWorldTransforms();
        CHECK(observer.Take().empty());
    }

    SECTION("An instance's content, made, emptied and made again, and a copy for it")
    {
        // Authored, so told
        const Entity instance = CreateSceneInstance(crate, scene, {}, assets, {});
        REQUIRE(instance);
        CHECK(observer.Take() == Told{ "create crate" });
        CHECK(instance.Get<RelationshipComponent>().Children.size() == 1);

        EmptySceneInstance(instance, scene);
        CHECK(instance.Get<RelationshipComponent>().Children.empty());
        ExpandSceneInstances(scene, assets, {});
        CHECK(instance.Get<RelationshipComponent>().Children.size() == 1);

        const Entity derived = SceneInternal::CopyEntityDerived(scene.Entities(), lamp.GetRaw(), scene.Entities(), {}, assets.Types(), true);
        CHECK(derived.Has<LightComponent>());

        CHECK(observer.Take().empty());
    }

    SECTION("An authored copy is told, which a derived one isn't")
    {
        const Entity copy = CopyEntity(lamp, scene.Entities(), {}, assets.Types(), false);
        CHECK(copy.Has<LightComponent>());
        CHECK_FALSE(observer.Take().empty());
    }

    SECTION("A scene whose observer was taken away")
    {
        scene.SetObserver(nullptr);

        lamp.Patch<LightComponent>([](LightComponent& c) { c.Intensity = 9.0f; });
        scene.CreateEntity("Other");
        scene.PatchSettings([](SceneSettings& settings) { settings.Environment.Exposure = 3.0f; });
        scene.DestroyEntity(lamp);

        CHECK(observer.Take().empty());
    }
}
