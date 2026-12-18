#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/project/project_runtime.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/scene_fragment.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/types/type_builder.hpp>

#include "support/engine_resources.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
    constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";

    std::string SceneWith(std::string_view entities)
    {
        return R"({ "version": 1, "entities": [ )" + std::string(entities) + " ] }";
    }

    std::string InstanceOf(std::string_view name, std::string_view path)
    {
        return R"({ "id": "00000000-0000-4000-8000-000000000001", "name": ")" + std::string(name) + R"(", "instance": ")" + std::string(path) + R"(" })";
    }

    EntityID IdOf(Entity entity) { return entity.GetComponent<NameComponent>().Id; }

    std::vector<entt::entity> ChildrenOf(Entity entity) { return entity.GetComponent<RelationshipComponent>().Children; }

    Entity Child(Scene& scene, Entity parent, size_t index) { return scene.GetEntity(ChildrenOf(parent).at(index)); }

    void CheckNear(const glm::mat4& a, const glm::mat4& b)
    {
        for (int column = 0; column < 4; ++column)
        {
            for (int row = 0; row < 4; ++row)
                CHECK(a[column][row] == Approx(b[column][row]).margin(0.001));
        }
    }

    struct Fixture
    {
        TempFolder Temp;
        ProjectRuntime Runtime{ tests::GetEngineResources(), Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        Scene Level;
        Scene Other;

        // Whether two entities are the same but for their ids, with what is under them
        bool SameApartFromIds(Entity a, Entity b) const
        {
            SceneEntities scratch;
            const Entity copy = CopyEntity(b, scratch, Entity{}, Assets.Types(), false);
            copy.GetComponent<NameComponent>().Id = IdOf(a);

            if (!SameEntity(a, copy, Assets.Types()))
                return false;

            const std::vector<entt::entity> first = ChildrenOf(a);
            const std::vector<entt::entity> second = ChildrenOf(b);

            if (first.size() != second.size())
                return false;

            for (size_t index = 0; index < first.size(); ++index)
            {
                if (!SameApartFromIds(a.GetEntities()->GetEntity(first[index]), b.GetEntities()->GetEntity(second[index])))
                    return false;
            }

            return true;
        }

        // A scene file loaded and expanded, as the editor opens one
        Scene& Open(std::string_view path)
        {
            const SceneID id = Assets.Load<Scene>(path);
            REQUIRE(id);

            Scene& scene = Assets.Edit(id);
            ExpandSceneInstances(scene, Assets, id);
            return scene;
        }
    };
}

TEST_CASE_METHOD(Fixture, "A duplicate is the same but for its ids, and comes right after the original", "[scene fragment]")
{
    const TypeRegistration* health = Runtime.Types().RegisterRuntimeComponent("health", "Health").Field("max", "Max", int32_t{ 3 }).Type();
    REQUIRE(health);

    const Entity before = Level.CreateEntity("Before");
    const Entity parent = Level.CreateEntity("Parent");
    const Entity after = Level.CreateEntity("After");
    parent.AddComponent<LightComponent>(LightComponent{ .Intensity = 4.0f });
    parent.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 2.0f, 3.0f);
    parent.GetComponent<NameComponent>().Active = false;
    parent.GetRegistry().emplace<UnknownComponents>(parent.GetHandle(), UnknownComponents{ { { "script", R"({ "a": 1 })" } } });

    const Entity child = Level.CreateEntity("Child", parent);
    health->Component->Add(child);
    const Entity grandchild = Level.CreateEntity("Grandchild", child);

    const std::vector<Entity> selected{ parent };
    const std::vector<Entity> made = scene_fragments::Duplicate(Level, selected, Assets, SceneID{});

    REQUIRE(made.size() == 1);
    const Entity copy = made[0];

    CHECK(IdOf(copy) != IdOf(parent));
    CHECK(SameApartFromIds(parent, copy));

    const Entity copiedChild = Child(Level, copy, 0);
    CHECK(IdOf(copiedChild) != IdOf(child));
    CHECK(IdOf(Child(Level, copiedChild, 0)) != IdOf(grandchild));

    REQUIRE(Level.GetRoots().size() == 4);
    CHECK(Level.GetRoots()[0] == before.GetHandle());
    CHECK(Level.GetRoots()[1] == parent.GetHandle());
    CHECK(Level.GetRoots()[2] == copy.GetHandle());
    CHECK(Level.GetRoots()[3] == after.GetHandle());

    SECTION("Entities under another of them are copied with it, once")
    {
        const std::vector<Entity> both{ child, parent, grandchild };

        CHECK(scene_fragments::Duplicate(Level, both, Assets, SceneID{}).size() == 1);
    }

    SECTION("A child's copy is its parent's next child")
    {
        const std::vector<Entity> one{ child };
        const std::vector<Entity> again = scene_fragments::Duplicate(Level, one, Assets, SceneID{});

        REQUIRE(again.size() == 1);
        CHECK(again[0].GetComponent<RelationshipComponent>().Parent == parent.GetHandle());
        CHECK(Level.GetSiblingIndex(again[0]) == Level.GetSiblingIndex(child) + 1);
    }
}

TEST_CASE_METHOD(Fixture, "Duplicating an instance root gives another instance, with what is in it", "[scene fragment]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1", "name": "Lid", "children": [ { "id": "00000000-0000-4000-8000-0000000000a2", "name": "Knob" } ] }, { "id": "00000000-0000-4000-8000-0000000000a3", "name": "Base" })"));
    Temp.Write("level.scene", SceneWith(InstanceOf("Crate", "crate.scene")));
    Assets.Refresh();
    Scene& scene = Open("level.scene");

    const Entity root = scene.GetEntity(scene.GetRoots()[0]);
    REQUIRE(ChildrenOf(root).size() == 2);

    const std::vector<Entity> selected{ root };
    const std::vector<Entity> made = scene_fragments::Duplicate(scene, selected, Assets, Assets.Database().Find<Scene>("level.scene"));

    REQUIRE(made.size() == 1);
    const Entity copy = made[0];

    CHECK(copy.GetComponent<SceneInstanceComponent>().Scene == root.GetComponent<SceneInstanceComponent>().Scene);
    CHECK_FALSE(copy.HasComponent<InstancedComponent>());
    REQUIRE(ChildrenOf(copy).size() == 2);
    CHECK(Child(scene, copy, 0).HasComponent<InstancedComponent>());
    CHECK(Child(scene, copy, 0).GetComponent<NameComponent>().Name == "Lid");
    CHECK(ChildrenOf(Child(scene, copy, 0)).size() == 1);

    // Its own entities are still the instance's, and the copy's are the same ones
    CHECK(IdOf(Child(scene, copy, 0)) == IdOf(Child(scene, root, 0)));
    CHECK(IdOf(copy) != IdOf(root));
}

TEST_CASE_METHOD(Fixture, "What is pasted gets ids of its own, and the references among the entities follow", "[scene fragment]")
{
    const TypeRegistration* follower = Runtime.Types().RegisterRuntimeComponent("follower", "Follower").Field("target", "Target", EntityID{}).Type();
    REQUIRE(follower);

    const Entity outside = Level.CreateEntity("Outside");
    const Entity parent = Level.CreateEntity("Parent");
    const Entity child = Level.CreateEntity("Child", parent);
    follower->Component->Add(child);
    follower->Component->Add(parent);

    const auto target = [&](Entity entity) -> EntityID& { return std::get<EntityID>(static_cast<RuntimeComponent*>(follower->Component->Get(entity))->Values[0]); };
    target(child) = IdOf(parent);
    target(parent) = IdOf(outside);

    const std::vector<Entity> selected{ parent };
    const std::string text = scene_fragments::Write(Level, selected, Assets);

    SECTION("In the same scene")
    {
        const std::vector<Entity> made = scene_fragments::Paste(text, Level, Entity{}, 0, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        const Entity copy = made[0];
        const Entity copiedChild = Child(Level, copy, 0);

        CHECK(IdOf(copy) != IdOf(parent));
        CHECK(IdOf(copiedChild) != IdOf(child));
        CHECK(target(copiedChild) == IdOf(copy));
        CHECK(target(copy) == IdOf(outside));

        // The originals are as they were
        CHECK(target(child) == IdOf(parent));
        CHECK(Level.GetRoots()[0] == copy.GetHandle());
    }

    SECTION("In a scene that doesn't have what they point at outside")
    {
        const std::vector<Entity> made = scene_fragments::Paste(text, Other, Entity{}, 0, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        const Entity copiedChild = Child(Other, made[0], 0);

        CHECK(target(copiedChild) == IdOf(made[0]));
        CHECK_FALSE(target(made[0]));
    }

    SECTION("In a scene that has it")
    {
        const Entity same = Other.CreateEntity("Same");
        same.GetComponent<NameComponent>().Id = IdOf(outside);

        const std::vector<Entity> made = scene_fragments::Paste(text, Other, Entity{}, 0, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        CHECK(target(made[0]) == IdOf(same));
    }
}

TEST_CASE_METHOD(Fixture, "Pasting puts the roots at the index, in order, and keeps them where they were in the world", "[scene fragment]")
{
    const Entity first = Level.CreateEntity("First");
    const Entity second = Level.CreateEntity("Second");
    first.GetComponent<TransformComponent>().Position = glm::vec3(5.0f, 0.0f, 0.0f);
    second.GetComponent<TransformComponent>().Position = glm::vec3(0.0f, 7.0f, 0.0f);
    second.GetComponent<TransformComponent>().RotationDegrees = glm::vec3(0.0f, 30.0f, 0.0f);

    const std::vector<Entity> selected{ first, second };
    const std::string text = scene_fragments::Write(Level, selected, Assets);

    const Entity parent = Other.CreateEntity("Parent");
    parent.GetComponent<TransformComponent>().Position = glm::vec3(-3.0f, 1.0f, 2.0f);
    parent.GetComponent<TransformComponent>().RotationDegrees = glm::vec3(0.0f, 90.0f, 0.0f);
    parent.GetComponent<TransformComponent>().Scale = glm::vec3(2.0f, 2.0f, 2.0f);
    const Entity existing = Other.CreateEntity("Existing", parent);

    const std::vector<Entity> made = scene_fragments::Paste(text, Other, parent, 0, Assets, SceneID{});

    REQUIRE(made.size() == 2);
    CHECK(ChildrenOf(parent) == std::vector{ made[0].GetHandle(), made[1].GetHandle(), existing.GetHandle() });
    CHECK(made[0].GetComponent<NameComponent>().Name == "First");
    CHECK(made[1].GetComponent<NameComponent>().Name == "Second");

    CheckNear(Other.ComputeWorldMatrix(made[0]), Level.ComputeWorldMatrix(first));
    CheckNear(Other.ComputeWorldMatrix(made[1]), Level.ComputeWorldMatrix(second));
}

TEST_CASE_METHOD(Fixture, "A text that isn't entities pastes nothing, and says nothing", "[scene fragment]")
{
    const LogCounter errors(LogLevel::Error, "");
    const LogCounter warnings(LogLevel::Warn, "");

    CHECK(scene_fragments::Paste("", Level, Entity{}, 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste("hello there", Level, Entity{}, 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste("{ not json", Level, Entity{}, 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste("[ 1, 2 ]", Level, Entity{}, 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste(R"({ "crimson": "component", "type": "light", "values": {} })", Level, Entity{}, 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste(R"({ "crimson": 3 })", Level, Entity{}, 0, Assets, SceneID{}).empty());

    CHECK(errors.Count() == 0);
    CHECK(warnings.Count() == 0);
    CHECK(Level.GetRoots().empty());
}

TEST_CASE_METHOD(Fixture, "A broken fragment is an error, and pastes nothing", "[scene fragment]")
{
    const LogCounter errors(LogLevel::Error, "Can't paste");

    CHECK(scene_fragments::Paste(R"({ "crimson": "entities", "entities": [ { "name": "No id" } ] })", Level, Entity{}, 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste(R"({ "crimson": "entities" })", Level, Entity{}, 0, Assets, SceneID{}).empty());

    CHECK(errors.Count() == 2);
    CHECK(Level.GetRoots().empty());
}

TEST_CASE_METHOD(Fixture, "A fragment with an instance of the scene it is pasted in is refused", "[scene fragment]")
{
    Temp.Write("host.scene", SceneWith(""));
    Temp.Write("uses_host.scene", SceneWith(InstanceOf("Host", "host.scene")));
    Assets.Refresh();

    const SceneID host = Assets.Load<Scene>("host.scene");
    const SceneID usesHost = Assets.Load<Scene>("uses_host.scene");
    REQUIRE(host);
    REQUIRE(usesHost);

    const Entity instance = CreateSceneInstance(usesHost, Other, {}, Assets.Types(), Assets, SceneID{});
    REQUIRE(instance);

    const std::vector<Entity> selected{ instance };
    const std::string text = scene_fragments::Write(Other, selected, Assets);

    const LogCounter errors(LogLevel::Error, "contain itself");
    CHECK(scene_fragments::Paste(text, Level, Entity{}, 0, Assets, host).empty());
    CHECK(errors.Count() == 1);
    CHECK(Level.GetRoots().empty());

    SECTION("Anywhere else it is an instance again")
    {
        const std::vector<Entity> made = scene_fragments::Paste(text, Level, Entity{}, 0, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        CHECK(made[0].HasComponent<SceneInstanceComponent>());
        CHECK(ChildrenOf(made[0]).size() == 1);
        CHECK(Child(Level, made[0], 0).HasComponent<InstancedComponent>());
    }
}

TEST_CASE_METHOD(Fixture, "A component's values go from one entity to another, an asset reference with them", "[scene fragment]")
{
    Temp.Write("meshes/thing.obj", kTriangleObj);
    Assets.Refresh();

    const MeshID mesh = Assets.Database().Find<Mesh>("meshes/thing.obj");
    REQUIRE(mesh);

    const TypeRegistration* light = Assets.Types().Find<LightComponent>();
    const TypeRegistration* renderer = Assets.Types().Find<MeshRendererComponent>();
    REQUIRE(light);
    REQUIRE(renderer);

    const Entity source = Level.CreateEntity("Source");
    source.AddComponent<LightComponent>(LightComponent{ .Type = LightType::Spot, .Intensity = 8.0f, .Range = 21.0f });
    source.AddComponent<MeshRendererComponent>().MeshAsset = mesh;

    const Entity target = Level.CreateEntity("Target");
    target.AddComponent<LightComponent>(LightComponent{ .Intensity = 1.0f });

    SECTION("Onto a component of the same type")
    {
        const std::string text = component_values::Write(*light, source, Assets.Context());
        REQUIRE(component_values::TypeOf(text, Assets.Types()) == light);

        REQUIRE(component_values::Paste(text, target, Level, Assets));
        CHECK(target.GetComponent<LightComponent>() == source.GetComponent<LightComponent>());
    }

    SECTION("An asset comes along, and is loaded")
    {
        REQUIRE_FALSE(Assets.Find(mesh));

        const std::string text = component_values::Write(*renderer, source, Assets.Context());
        REQUIRE(component_values::Paste(text, target, Level, Assets));

        REQUIRE(target.HasComponent<MeshRendererComponent>());
        CHECK(target.GetComponent<MeshRendererComponent>().MeshAsset == mesh);
        CHECK(Assets.Find(mesh));
    }

    SECTION("As a new component when the entity has none")
    {
        const Entity bare = Level.CreateEntity("Bare");
        const std::string text = component_values::Write(*light, source, Assets.Context());

        REQUIRE(component_values::Paste(text, bare, Level, Assets));
        CHECK(bare.GetComponent<LightComponent>() == source.GetComponent<LightComponent>());
    }

    SECTION("The transform's values are the entity's own")
    {
        source.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 2.0f, 3.0f);
        source.GetComponent<TransformComponent>().Scale = glm::vec3(2.0f);

        const TypeRegistration* transform = Assets.Types().Find<TransformComponent>();
        REQUIRE(transform);
        REQUIRE(component_values::Paste(component_values::Write(*transform, source, Assets.Context()), target, Level, Assets));

        CHECK(target.GetComponent<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
        CHECK(target.GetComponent<TransformComponent>().Scale == glm::vec3(2.0f));
    }
}

TEST_CASE_METHOD(Fixture, "Pasted values keep an entity reference only where that entity is", "[scene fragment]")
{
    const TypeRegistration* follower = Runtime.Types().RegisterRuntimeComponent("follower", "Follower")
        .Field("speed", "Speed", 1.0f)
        .Field("target", "Target", EntityID{})
        .Type();
    REQUIRE(follower);

    const Entity leader = Level.CreateEntity("Leader");
    const Entity source = Level.CreateEntity("Source");
    follower->Component->Add(source);

    auto& values = static_cast<RuntimeComponent*>(follower->Component->Get(source))->Values;
    values[0] = 4.5f;
    values[1] = IdOf(leader);

    const std::string text = component_values::Write(*follower, source, Assets.Context());

    const auto pasted = [&](Scene& scene) -> const RuntimeComponent&
    {
        const Entity entity = scene.CreateEntity("Pasted");
        REQUIRE(component_values::Paste(text, entity, scene, Assets));
        return *static_cast<RuntimeComponent*>(follower->Component->Get(entity));
    };

    const RuntimeComponent& here = pasted(Level);
    CHECK(std::get<float>(here.Values[0]) == 4.5f);
    CHECK(std::get<EntityID>(here.Values[1]) == IdOf(leader));

    const RuntimeComponent& elsewhere = pasted(Other);
    CHECK(std::get<float>(elsewhere.Values[0]) == 4.5f);
    CHECK_FALSE(std::get<EntityID>(elsewhere.Values[1]));
}

TEST_CASE_METHOD(Fixture, "Values only belong to the type they were written from", "[scene fragment]")
{
    const TypeRegistration* light = Assets.Types().Find<LightComponent>();
    const TypeRegistration* camera = Assets.Types().Find<CameraComponent>();
    REQUIRE(light);
    REQUIRE(camera);

    const Entity entity = Level.CreateEntity("Entity");
    entity.AddComponent<LightComponent>();

    const std::string text = component_values::Write(*light, entity, Assets.Context());

    CHECK(component_values::TypeOf(text, Assets.Types()) == light);
    CHECK(component_values::TypeOf(text, Assets.Types()) != camera);

    const LogCounter errors(LogLevel::Error, "");
    CHECK_FALSE(component_values::TypeOf("", Assets.Types()));
    CHECK_FALSE(component_values::TypeOf("some text", Assets.Types()));
    CHECK_FALSE(component_values::TypeOf(scene_fragments::Write(Level, std::vector<Entity>{ entity }, Assets), Assets.Types()));
    CHECK_FALSE(component_values::TypeOf(R"({ "crimson": "component", "type": "nope", "values": {} })", Assets.Types()));
    CHECK_FALSE(component_values::TypeOf(R"({ "crimson": "component", "type": "mesh", "values": {} })", Assets.Types()));
    CHECK_FALSE(component_values::Paste("some text", entity, Level, Assets));

    // An entity without that component has nothing to write
    CHECK(component_values::Write(*camera, entity, Assets.Context()).empty());
    CHECK(errors.Count() == 0);
}
