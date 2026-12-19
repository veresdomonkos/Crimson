#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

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
    auto& transform = entity.GetComponent<TransformComponent>();
    transform.Position = position;
    transform.Scale = scale;

    entity.AddComponent<MeshRendererComponent>().MeshAsset = assets.Load<Mesh>("box.obj");

    return entity;
}

TEST_CASE("An entity the editor makes has a name, an id, a transform and a relationship, and is active", "[scene]")
{
    Scene scene;
    const Entity entity = scene.CreateEntity("Thing");

    CHECK(entity);
    CHECK(entity.GetComponent<NameComponent>().Name == "Thing");
    CHECK(entity.GetComponent<IdComponent>().Id);
    CHECK(entity.HasComponent<TransformComponent>());
    CHECK(entity.HasComponent<RelationshipComponent>());
    CHECK_FALSE(entity.HasComponent<InactiveComponent>());
    REQUIRE(scene.GetRoots().size() == 1);
    CHECK(scene.GetRoots()[0] == entity.GetRaw());
}

TEST_CASE("An entity made without a name has none, as a runtime spawn has", "[scene]")
{
    Scene scene;
    const EntityID id = EntityID::Generate();
    const Entity entity = scene.Entities().Create(id, Entity{});

    CHECK(entity.GetComponent<IdComponent>().Id == id);
    CHECK(entity.HasComponent<TransformComponent>());
    CHECK(entity.HasComponent<RelationshipComponent>());
    CHECK_FALSE(entity.HasComponent<NameComponent>());
    CHECK_FALSE(entity.HasComponent<InactiveComponent>());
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
    CHECK(child.GetComponent<RelationshipComponent>().Parent == parent.GetRaw());
    CHECK(parent.GetComponent<RelationshipComponent>().Children == std::vector{ child.GetRaw() });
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
    CHECK(parent.GetComponent<RelationshipComponent>().Children.empty());
}

TEST_CASE("Reparenting refuses to make a loop", "[scene]")
{
    Scene scene;
    const Entity a = scene.CreateEntity("A");
    const Entity b = scene.CreateEntity("B", a);
    const Entity c = scene.CreateEntity("C", b);

    CHECK_FALSE(scene.SetParent(a, a));
    CHECK_FALSE(scene.SetParent(a, c));

    CHECK((a.GetComponent<RelationshipComponent>().Parent == entt::null));
    CHECK(c.GetComponent<RelationshipComponent>().Parent == b.GetRaw());
}

TEST_CASE("An entity that is gone can't be reparented", "[scene]")
{
    Scene scene;
    const Entity a = scene.CreateEntity("A");
    const Entity b = scene.CreateEntity("B");

    scene.DestroyEntity(a);

    CHECK_FALSE(scene.SetParent(a, b));
    CHECK(b.GetComponent<RelationshipComponent>().Children.empty());
    CHECK(scene.GetRoots().size() == 1);
}

TEST_CASE("Nothing goes under a parent that is gone", "[scene]")
{
    Scene scene;
    const Entity a = scene.CreateEntity("A");
    const Entity p = scene.CreateEntity("P");
    a.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 2.0f, 3.0f);

    scene.DestroyEntity(p);

    CHECK_FALSE(scene.SetParent(a, p));
    CHECK((a.GetComponent<RelationshipComponent>().Parent == entt::null));
    CheckNear(a.GetComponent<TransformComponent>().Position, glm::vec3(1.0f, 2.0f, 3.0f));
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
    CHECK((c.GetComponent<RelationshipComponent>().Parent == entt::null));
}

TEST_CASE("Reparenting keeps the entity where it is in the world", "[scene]")
{
    Scene scene;

    const Entity parent = scene.CreateEntity("Parent");
    auto& parentTransform = parent.GetComponent<TransformComponent>();
    parentTransform.Position = glm::vec3(10.0f, 0.0f, 0.0f);
    parentTransform.RotationDegrees = glm::vec3(0.0f, 40.0f, 0.0f);
    parentTransform.Scale = glm::vec3(2.0f);

    const Entity entity = scene.CreateEntity("Entity");
    auto& transform = entity.GetComponent<TransformComponent>();
    transform.Position = glm::vec3(1.0f, 2.0f, 3.0f);
    transform.RotationDegrees = glm::vec3(30.0f, 0.0f, 0.0f);

    const glm::mat4 before = scene.ComputeWorldMatrix(entity);

    REQUIRE(scene.SetParent(entity, parent));
    CHECK(entity.GetComponent<RelationshipComponent>().Parent == parent.GetRaw());
    CheckNear(scene.ComputeWorldMatrix(entity), before);

    SECTION("And when becoming a root again")
    {
        REQUIRE(scene.SetParent(entity, Entity{}));
        CHECK((entity.GetComponent<RelationshipComponent>().Parent == entt::null));
        CHECK(scene.GetRoots().size() == 2);
        CheckNear(scene.ComputeWorldMatrix(entity), before);
    }
}

// Converting to angles at gimbal lock loses precision in float, about 0.02 degrees. This pins that it stays that small.
TEST_CASE("Reparenting under a parent turned exactly 90 degrees stays close", "[scene]")
{
    Scene scene;

    const Entity parent = scene.CreateEntity("Parent");
    parent.GetComponent<TransformComponent>().RotationDegrees = glm::vec3(0.0f, 90.0f, 0.0f);

    const Entity entity = scene.CreateEntity("Entity");
    entity.GetComponent<TransformComponent>().RotationDegrees = glm::vec3(30.0f, 0.0f, 0.0f);

    const glm::mat4 before = scene.ComputeWorldMatrix(entity);

    REQUIRE(scene.SetParent(entity, parent));
    CheckNear(scene.ComputeWorldMatrix(entity), before, 0.001f);
}

TEST_CASE("World transforms combine the parents", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);

    parent.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 0.0f, 0.0f);
    parent.GetComponent<TransformComponent>().Scale = glm::vec3(2.0f);
    child.GetComponent<TransformComponent>().Position = glm::vec3(0.0f, 3.0f, 0.0f);

    scene.UpdateWorldTransforms();

    CheckNear(glm::vec3(child.GetComponent<TransformComponent>().World[3]), glm::vec3(1.0f, 6.0f, 0.0f));
    CheckNear(child.GetComponent<TransformComponent>().World, scene.ComputeWorldMatrix(child));
}

TEST_CASE("An inactive entity also disables its children", "[scene]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);

    parent.AddComponent<InactiveComponent>();
    scene.UpdateWorldTransforms();

    CHECK_FALSE(parent.GetComponent<TransformComponent>().ActiveInHierarchy);
    CHECK_FALSE(child.GetComponent<TransformComponent>().ActiveInHierarchy);
    CHECK_FALSE(child.HasComponent<InactiveComponent>());

    parent.RemoveComponent<InactiveComponent>();
    scene.UpdateWorldTransforms();

    CHECK(child.GetComponent<TransformComponent>().ActiveInHierarchy);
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
        near.AddComponent<InactiveComponent>();
        scene.UpdateWorldTransforms();
        CHECK(scene.Raycast(origin, forward, boxes.Assets) == far);
    }

    SECTION("Skips entities without a loaded mesh")
    {
        const Entity box = CreateBox(scene, boxes.Assets, "Box", glm::vec3(0.0f));
        box.GetComponent<MeshRendererComponent>().MeshAsset = {};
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
        gone.GetComponent<MeshRendererComponent>().MeshAsset = {};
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

    const auto order = [&] { return parent.GetComponent<RelationshipComponent>().Children; };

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
    second.GetComponent<TransformComponent>().Position = glm::vec3(10.0f, 0.0f, 0.0f);
    second.GetComponent<TransformComponent>().Scale = glm::vec3(2.0f);

    const Entity a = scene.CreateEntity("A", second);
    const Entity b = scene.CreateEntity("B", second);
    const Entity c = scene.CreateEntity("C", second);
    const Entity mover = scene.CreateEntity("Mover", first);
    mover.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 2.0f, 3.0f);

    const glm::mat4 world = scene.ComputeWorldMatrix(mover);
    const auto order = [&] { return second.GetComponent<RelationshipComponent>().Children; };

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
        CHECK(child.GetComponent<RelationshipComponent>().Parent == mover.GetRaw());
        CHECK(scene.GetSiblingIndex(first) == 0);
    }
}
