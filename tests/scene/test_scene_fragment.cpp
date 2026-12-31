#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/scene_fragment.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/reflection/type_builder.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>

#include "scene_internal.hpp"
#include "support/log_counter.hpp"
#include "support/same_entity.hpp"
#include "support/scene_files.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::LogCounter;
using crimson::tests::RegisterScriptComponent;
using crimson::tests::SameEntity;
using crimson::tests::SceneOf;
using crimson::tests::SceneWith;
using crimson::tests::ScriptValue;
using crimson::tests::SetScriptValue;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;

namespace
{
    constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";

    // Gives the entity the component the text holds the values of, as the editor does. Returns whether it holds any.
    bool Paste(std::string_view text, Entity entity, const Scene& scene, const AssetManager& assets)
    {
        const AnyValue values = component_values::Read(text, scene, assets);
        if (!values)
            return false;

        const TypeInfo& type = *values.Type();
        if (!entity.Has(type))
            entity.Emplace(type);

        entity.Patch(type, [&](MutAnyPtr component) { type.Object.Assign(component, values.View()); });
        return true;
    }

    std::string InstanceOf(std::string_view name, std::string_view path)
    {
        return R"({ "id": "00000000-0000-4000-8000-000000000001", "name": ")" + std::string(name) + R"(", "instance": ")" + std::string(path) + R"(" })";
    }

    EntityID IdOf(Entity entity) { return entity.Get<IdComponent>().Id; }

    std::vector<entt::entity> ChildrenOf(Entity entity) { return entity.Get<RelationshipComponent>().Children; }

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
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        Scene Level;
        Scene Other;

        // Whether two entities are the same but for their ids, with what is under them
        bool SameApartFromIds(Entity a, Entity b) const
        {
            SceneEntities scratch;
            const Entity copy = CopyEntityAlone(b, IdOf(a), scratch, scratch.GetRoot(), Assets.Types());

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

        // A scene file loaded and opened into Level, with its instances expanded, as the editor opens one
        Scene& Open(std::string_view path)
        {
            const SceneID id = Assets.Load<SceneAsset>(path);
            REQUIRE(id);

            Level.Open(Assets.Get(id), Assets, id);
            return Level;
        }
    };
}

TEST_CASE_METHOD(Fixture, "A duplicate is the same but for its ids, and comes right after the original", "[scene fragment]")
{
    const TypeInfo* health = RegisterScriptComponent(Runtime.Types(), "health", "Health", { { "max", "Max", int32_t{ 3 } } });
    REQUIRE(health);

    const Entity before = Level.CreateEntity("Before");
    const Entity parent = Level.CreateEntity("Parent");
    const Entity after = Level.CreateEntity("After");
    parent.Emplace<LightComponent>(LightComponent{ .Intensity = 4.0f });
    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });
    parent.Emplace<InactiveComponent>();
    SceneInternal::Registry(*parent.GetEntities()).emplace<UnknownComponents>(parent.GetRaw(), UnknownComponents{ { { "script", R"({ "a": 1 })" } } });

    const Entity child = Level.CreateEntity("Child", parent);
    child.Emplace(*health);
    const Entity grandchild = Level.CreateEntity("Grandchild", child);

    const std::vector<ConstEntity> selected{ parent };
    const std::vector<Entity> made = scene_fragments::Duplicate(Level, selected, Assets, SceneID{});

    REQUIRE(made.size() == 1);
    const Entity copy = made[0];

    CHECK(IdOf(copy) != IdOf(parent));
    CHECK(SameApartFromIds(parent, copy));

    const Entity copiedChild = Child(Level, copy, 0);
    CHECK(IdOf(copiedChild) != IdOf(child));
    CHECK(IdOf(Child(Level, copiedChild, 0)) != IdOf(grandchild));

    REQUIRE(UnderRoot(Level).size() == 4);
    CHECK(UnderRoot(Level)[0] == before.GetRaw());
    CHECK(UnderRoot(Level)[1] == parent.GetRaw());
    CHECK(UnderRoot(Level)[2] == copy.GetRaw());
    CHECK(UnderRoot(Level)[3] == after.GetRaw());

    SECTION("Entities under another of them are copied with it, once")
    {
        const std::vector<ConstEntity> both{ child, parent, grandchild };

        CHECK(scene_fragments::Duplicate(Level, both, Assets, SceneID{}).size() == 1);
    }

    SECTION("A child's copy is its parent's next child")
    {
        const std::vector<ConstEntity> one{ child };
        const std::vector<Entity> again = scene_fragments::Duplicate(Level, one, Assets, SceneID{});

        REQUIRE(again.size() == 1);
        CHECK(again[0].Get<RelationshipComponent>().Parent == parent.GetRaw());
        CHECK(Level.GetSiblingIndex(again[0]) == Level.GetSiblingIndex(child) + 1);
    }
}

TEST_CASE_METHOD(Fixture, "Duplicating an instance root gives another instance, with what is in it", "[scene fragment]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1", "name": "Lid", "children": [ { "id": "00000000-0000-4000-8000-0000000000a2", "name": "Knob" } ] }, { "id": "00000000-0000-4000-8000-0000000000a3", "name": "Base" })"));
    Temp.Write("level.scene", SceneWith(InstanceOf("Crate", "crate.scene")));
    Assets.Refresh();
    Scene& scene = Open("level.scene");

    const Entity root = scene.GetEntity(UnderRoot(scene)[0]);
    REQUIRE(ChildrenOf(root).size() == 2);

    const std::vector<ConstEntity> selected{ root };
    const std::vector<Entity> made = scene_fragments::Duplicate(scene, selected, Assets, Assets.Database().Find<SceneAsset>("level.scene"));

    REQUIRE(made.size() == 1);
    const Entity copy = made[0];

    CHECK(copy.Get<SceneInstanceComponent>().Scene == root.Get<SceneInstanceComponent>().Scene);
    CHECK_FALSE(copy.Has<InstancedComponent>());
    REQUIRE(ChildrenOf(copy).size() == 2);
    CHECK(Child(scene, copy, 0).Has<InstancedComponent>());
    CHECK(Child(scene, copy, 0).Get<NameComponent>().Name == "Lid");
    CHECK(ChildrenOf(Child(scene, copy, 0)).size() == 1);

    // What is in the copy has ids of its own too
    CHECK(IdOf(copy) != IdOf(root));
    CHECK(IdOf(Child(scene, copy, 0)) != IdOf(Child(scene, root, 0)));
    CHECK(scene.FindEntity(IdOf(Child(scene, copy, 0))) == Child(scene, copy, 0));
}

namespace
{
    // A level with an instance of a crate, which has a knob in an instance of its own, and doors with a target
    struct InstanceReferences : Fixture
    {
        const TypeInfo* Follower = RegisterScriptComponent(Runtime.Types(), "follower", "Follower", { { "target", "Target", EntityID{} } });
        SceneID CrateScene;
        Entity Crate;

        InstanceReferences()
        {
            Temp.Write("knob.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1", "name": "Knob" })"));
            Temp.Write("crate.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000b1", "name": "Lid" }, )" + InstanceOf("Handle", "knob.scene")));
            Assets.Refresh();

            CrateScene = Assets.Load<SceneAsset>("crate.scene");
            Crate = CreateSceneInstance(CrateScene, Level.GetRoot(), Assets, {});
            REQUIRE(Crate);
        }

        static Entity Knob(Scene& scene, Entity crate) { return Child(scene, Child(scene, crate, 1), 0); }

        Entity Door(Entity target, Entity parent = {})
        {
            const Entity door = Level.CreateEntity("Door", parent ? parent : Level.GetRoot());
            door.Emplace(*Follower);
            SetScriptValue(door, *Follower, "target", IdOf(target));
            return door;
        }

        EntityID Target(Entity door) const { return ScriptValue<EntityID>(door, *Follower, "target"); }
    };
}

TEST_CASE_METHOD(InstanceReferences, "A copy of a door and the instance it opens names the copied instance's entity", "[scene fragment]")
{
    SECTION("Both on their own")
    {
        const Entity toLid = Door(Child(Level, Crate, 0));
        const Entity toKnob = Door(Knob(Level, Crate));
        const Entity toCrate = Door(Crate);
        const std::vector<ConstEntity> all{ toLid, toKnob, toCrate, Crate };
        const std::vector<Entity> made = scene_fragments::Duplicate(Level, all, Assets, SceneID{});

        REQUIRE(made.size() == 4);
        CHECK(Level.FindEntity(Target(made[0])) == Child(Level, made[3], 0));
        CHECK(Level.FindEntity(Target(made[1])) == Knob(Level, made[3]));
        CHECK(Level.FindEntity(Target(made[2])) == made[3]);

        // The originals still name the original
        CHECK(Level.FindEntity(Target(toLid)) == Child(Level, Crate, 0));
        CHECK(Level.FindEntity(Target(toKnob)) == Knob(Level, Crate));
        CHECK(Level.FindEntity(Target(toCrate)) == Crate);
    }

    SECTION("Under an entity that is copied")
    {
        const Entity room = Level.CreateEntity("Room");
        const Entity crate = CreateSceneInstance(CrateScene, room, Assets, {});
        Door(Knob(Level, crate), room);

        const std::vector<ConstEntity> all{ room };
        const std::vector<Entity> made = scene_fragments::Duplicate(Level, all, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        CHECK(Level.FindEntity(Target(Child(Level, made[0], 1))) == Knob(Level, Child(Level, made[0], 0)));
    }

    SECTION("The door alone keeps the original")
    {
        const std::vector<ConstEntity> all{ Door(Knob(Level, Crate)) };
        const std::vector<Entity> made = scene_fragments::Duplicate(Level, all, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        CHECK(Level.FindEntity(Target(made[0])) == Knob(Level, Crate));
    }
}

TEST_CASE_METHOD(InstanceReferences, "A pasted door names the entity of the instance that is pasted with it", "[scene fragment]")
{
    const Entity door = Door(Knob(Level, Crate));
    const std::string both = scene_fragments::Write(std::vector<ConstEntity>{ door, Crate }, Assets);
    const std::string alone = scene_fragments::Write(std::vector<ConstEntity>{ door }, Assets);

    SECTION("After the original was deleted")
    {
        Level.DestroyEntity(Crate);
        const std::vector<Entity> made = scene_fragments::Paste(both, Level, Level.GetRoot(), 0, Assets, SceneID{});

        REQUIRE(made.size() == 2);
        CHECK(Level.FindEntity(Target(made[0])) == Knob(Level, made[1]));
    }

    SECTION("In another scene")
    {
        const std::vector<Entity> made = scene_fragments::Paste(both, Other, Other.GetRoot(), 0, Assets, SceneID{});

        REQUIRE(made.size() == 2);
        CHECK(Other.FindEntity(Target(made[0])) == Knob(Other, made[1]));
    }

    SECTION("Without the instance, in a scene that doesn't have it")
    {
        const std::vector<Entity> made = scene_fragments::Paste(alone, Other, Other.GetRoot(), 0, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        CHECK_FALSE(Target(made[0]));
    }

    SECTION("The door's values alone, where the instance is")
    {
        const Entity other = Level.CreateEntity("Other");
        REQUIRE(Paste(component_values::Write(*Follower, door, Assets.Database()), other, Level, Assets));
        CHECK(Level.FindEntity(Target(other)) == Knob(Level, Crate));
    }
}

TEST_CASE_METHOD(Fixture, "What is pasted gets ids of its own, and the references among the entities follow", "[scene fragment]")
{
    const TypeInfo* follower = RegisterScriptComponent(Runtime.Types(), "follower", "Follower", { { "target", "Target", EntityID{} } });
    REQUIRE(follower);

    const Entity outside = Level.CreateEntity("Outside");
    const Entity parent = Level.CreateEntity("Parent");
    const Entity child = Level.CreateEntity("Child", parent);
    child.Emplace(*follower);
    parent.Emplace(*follower);

    SetScriptValue(child, *follower, "target", IdOf(parent));
    SetScriptValue(parent, *follower, "target", IdOf(outside));

    const auto target = [&](Entity entity) { return ScriptValue<EntityID>(entity, *follower, "target"); };

    const std::vector<ConstEntity> selected{ parent };
    const std::string text = scene_fragments::Write(selected, Assets);

    SECTION("In the same scene")
    {
        const std::vector<Entity> made = scene_fragments::Paste(text, Level, Level.GetRoot(), 0, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        const Entity copy = made[0];
        const Entity copiedChild = Child(Level, copy, 0);

        CHECK(IdOf(copy) != IdOf(parent));
        CHECK(IdOf(copiedChild) != IdOf(child));
        CHECK(target(copiedChild) == IdOf(copy));
        CHECK(target(copy) == IdOf(outside));

        // The originals are as they were
        CHECK(target(child) == IdOf(parent));
        CHECK(UnderRoot(Level)[0] == copy.GetRaw());
    }

    SECTION("In a scene that doesn't have what they point at outside")
    {
        const std::vector<Entity> made = scene_fragments::Paste(text, Other, Other.GetRoot(), 0, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        const Entity copiedChild = Child(Other, made[0], 0);

        CHECK(target(copiedChild) == IdOf(made[0]));
        CHECK_FALSE(target(made[0]));
    }

    SECTION("In a scene that has it")
    {
        const Entity same = Other.Entities().Create("Same", IdOf(outside), Other.Entities().GetRoot());

        const std::vector<Entity> made = scene_fragments::Paste(text, Other, Other.GetRoot(), 0, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        CHECK(target(made[0]) == IdOf(same));
    }
}

TEST_CASE_METHOD(Fixture, "Pasting puts the roots at the index, in order, and keeps them where they were in the world", "[scene fragment]")
{
    const Entity first = Level.CreateEntity("First");
    const Entity second = Level.CreateEntity("Second");
    first.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(5.0f, 0.0f, 0.0f); });
    second.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(0.0f, 7.0f, 0.0f); });
    second.Patch<TransformComponent>([&](TransformComponent& c) { c.Rotation = glm::quat(glm::radians(glm::vec3(0.0f, 30.0f, 0.0f))); });

    const std::vector<ConstEntity> selected{ first, second };
    const std::string text = scene_fragments::Write(selected, Assets);

    const Entity parent = Other.CreateEntity("Parent");
    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(-3.0f, 1.0f, 2.0f); });
    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Rotation = glm::quat(glm::radians(glm::vec3(0.0f, 90.0f, 0.0f))); });
    parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Scale = glm::vec3(2.0f, 2.0f, 2.0f); });
    const Entity existing = Other.CreateEntity("Existing", parent);

    const std::vector<Entity> made = scene_fragments::Paste(text, Other, parent, 0, Assets, SceneID{});

    REQUIRE(made.size() == 2);
    CHECK(ChildrenOf(parent) == std::vector{ made[0].GetRaw(), made[1].GetRaw(), existing.GetRaw() });
    CHECK(made[0].Get<NameComponent>().Name == "First");
    CHECK(made[1].Get<NameComponent>().Name == "Second");

    CheckNear(made[0].Get<WorldTransformComponent>().Matrix, first.Get<WorldTransformComponent>().Matrix);
    CheckNear(made[1].Get<WorldTransformComponent>().Matrix, second.Get<WorldTransformComponent>().Matrix);
}

TEST_CASE_METHOD(Fixture, "A text that isn't entities pastes nothing, and says nothing", "[scene fragment]")
{
    const LogCounter errors(LogLevel::Error, "");
    const LogCounter warnings(LogLevel::Warn, "");

    CHECK(scene_fragments::Paste("", Level, Level.GetRoot(), 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste("hello there", Level, Level.GetRoot(), 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste("{ not json", Level, Level.GetRoot(), 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste("[ 1, 2 ]", Level, Level.GetRoot(), 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste(R"({ "crimson": "component", "type": "light", "values": {} })", Level, Level.GetRoot(), 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste(R"({ "crimson": 3 })", Level, Level.GetRoot(), 0, Assets, SceneID{}).empty());

    CHECK(errors.Count() == 0);
    CHECK(warnings.Count() == 0);
    CHECK(UnderRoot(Level).empty());
}

TEST_CASE_METHOD(Fixture, "A broken fragment is an error, and pastes nothing", "[scene fragment]")
{
    const LogCounter errors(LogLevel::Error, "Can't paste");

    CHECK(scene_fragments::Paste(R"({ "crimson": "entities", "entities": [ { "name": "No id" } ] })", Level, Level.GetRoot(), 0, Assets, SceneID{}).empty());
    CHECK(scene_fragments::Paste(R"({ "crimson": "entities" })", Level, Level.GetRoot(), 0, Assets, SceneID{}).empty());

    CHECK(errors.Count() == 2);
    CHECK(UnderRoot(Level).empty());
}

TEST_CASE_METHOD(Fixture, "Entities copied by an editor whose rotations were angles paste nothing, which is logged", "[scene fragment]")
{
    const LogCounter errors(LogLevel::Error, "'rotation' isn't a list of 4 numbers");
    const std::string text = R"({ "crimson": "entities", "entities": [ { "id": "00000000-0000-4000-8000-0000000000a1", "rotation": [0, 90, 0] } ] })";

    CHECK(scene_fragments::Paste(text, Level, Level.GetRoot(), 0, Assets, SceneID{}).empty());
    CHECK(UnderRoot(Level).empty());
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A fragment with an instance of the scene it is pasted in is refused", "[scene fragment]")
{
    Temp.Write("host.scene", SceneWith(""));
    Temp.Write("uses_host.scene", SceneWith(InstanceOf("Host", "host.scene")));
    Assets.Refresh();

    const SceneID host = Assets.Load<SceneAsset>("host.scene");
    const SceneID usesHost = Assets.Load<SceneAsset>("uses_host.scene");
    REQUIRE(host);
    REQUIRE(usesHost);

    const Entity instance = CreateSceneInstance(usesHost, Other.GetRoot(), Assets, SceneID{});
    REQUIRE(instance);

    const std::vector<ConstEntity> selected{ instance };
    const std::string text = scene_fragments::Write(selected, Assets);

    const LogCounter errors(LogLevel::Error, "contain itself");
    CHECK(scene_fragments::Paste(text, Level, Level.GetRoot(), 0, Assets, host).empty());
    CHECK(errors.Count() == 1);
    CHECK(UnderRoot(Level).empty());

    SECTION("Anywhere else it is an instance again")
    {
        const std::vector<Entity> made = scene_fragments::Paste(text, Level, Level.GetRoot(), 0, Assets, SceneID{});

        REQUIRE(made.size() == 1);
        CHECK(made[0].Has<SceneInstanceComponent>());
        CHECK(ChildrenOf(made[0]).size() == 1);
        CHECK(Child(Level, made[0], 0).Has<InstancedComponent>());
    }
}

TEST_CASE_METHOD(Fixture, "A component's values go from one entity to another, an asset reference with them", "[scene fragment]")
{
    Temp.Write("meshes/thing.obj", kTriangleObj);
    Assets.Refresh();

    const MeshID mesh = Assets.Database().Find<Mesh>("meshes/thing.obj");
    REQUIRE(mesh);

    const TypeInfo* light = &TypeOf<LightComponent>();
    const TypeInfo* renderer = &TypeOf<MeshRendererComponent>();
    REQUIRE(light);
    REQUIRE(renderer);

    const Entity source = Level.CreateEntity("Source");
    source.Emplace<LightComponent>(LightComponent{ .Type = LightType::Spot, .Intensity = 8.0f, .Range = 21.0f });
    source.Emplace<MeshRendererComponent>(MeshRendererComponent{ .MeshAsset = mesh });

    const Entity target = Level.CreateEntity("Target");
    target.Emplace<LightComponent>(LightComponent{ .Intensity = 1.0f });

    SECTION("Onto a component of the same type")
    {
        const std::string text = component_values::Write(*light, source, Assets.Database());
        REQUIRE(component_values::TypeOfText(text, Assets.Types()) == light);

        REQUIRE(Paste(text, target, Level, Assets));
        CHECK(target.Get<LightComponent>() == source.Get<LightComponent>());
    }

    SECTION("An asset comes along")
    {
        const std::string text = component_values::Write(*renderer, source, Assets.Database());
        REQUIRE(Paste(text, target, Level, Assets));

        REQUIRE(target.Has<MeshRendererComponent>());
        CHECK(target.Get<MeshRendererComponent>().MeshAsset == mesh);
    }

    SECTION("As a new component when the entity has none")
    {
        const Entity bare = Level.CreateEntity("Bare");
        const std::string text = component_values::Write(*light, source, Assets.Database());

        REQUIRE(Paste(text, bare, Level, Assets));
        CHECK(bare.Get<LightComponent>() == source.Get<LightComponent>());
    }

    SECTION("A key that no field has is ignored, as nothing is saved over")
    {
        const LogCounter warnings(LogLevel::Warn, "");

        REQUIRE(Paste(R"({ "crimson": "component", "type": "light", "values": { "intensity": 3.0, "nope": 1 } })", target, Level, Assets));
        CHECK(target.Get<LightComponent>().Intensity == 3.0f);
        CHECK(warnings.Count() == 0);
    }

    SECTION("A value of the wrong type pastes nothing")
    {
        const LogCounter errors(LogLevel::Error, "Can't paste what the clipboard holds");

        CHECK_FALSE(Paste(R"({ "crimson": "component", "type": "light", "values": { "intensity": "bright" } })", target, Level, Assets));
        CHECK(target.Get<LightComponent>().Intensity == 1.0f);
        CHECK(errors.Count() == 1);
    }

    SECTION("The transform's values are the entity's own")
    {
        source.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });
        source.Patch<TransformComponent>([&](TransformComponent& c) { c.Scale = glm::vec3(2.0f); });

        const TypeInfo* transform = &TypeOf<TransformComponent>();
        REQUIRE(transform);
        REQUIRE(Paste(component_values::Write(*transform, source, Assets.Database()), target, Level, Assets));

        CHECK(target.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
        CHECK(target.Get<TransformComponent>().Scale == glm::vec3(2.0f));
    }
}

TEST_CASE_METHOD(Fixture, "Pasted values keep an entity reference only where that entity is", "[scene fragment]")
{
    const TypeInfo* follower = RegisterScriptComponent(Runtime.Types(), "follower", "Follower", {
        { "speed", "Speed", 1.0f },
        { "target", "Target", EntityID{} } });
    REQUIRE(follower);

    const Entity leader = Level.CreateEntity("Leader");
    const Entity source = Level.CreateEntity("Source");
    source.Emplace(*follower);

    SetScriptValue(source, *follower, "speed", 4.5f);
    SetScriptValue(source, *follower, "target", IdOf(leader));

    const std::string text = component_values::Write(*follower, source, Assets.Database());

    const auto pasted = [&](Scene& scene)
    {
        const Entity entity = scene.CreateEntity("Pasted");
        REQUIRE(Paste(text, entity, scene, Assets));
        return entity;
    };

    const Entity here = pasted(Level);
    CHECK(ScriptValue<float>(here, *follower, "speed") == 4.5f);
    CHECK(ScriptValue<EntityID>(here, *follower, "target") == IdOf(leader));

    const Entity elsewhere = pasted(Other);
    CHECK(ScriptValue<float>(elsewhere, *follower, "speed") == 4.5f);
    CHECK_FALSE(ScriptValue<EntityID>(elsewhere, *follower, "target"));
}

TEST_CASE_METHOD(Fixture, "Values only belong to the type they were written from", "[scene fragment]")
{
    const TypeInfo* light = &TypeOf<LightComponent>();
    const TypeInfo* camera = &TypeOf<CameraComponent>();
    REQUIRE(light);
    REQUIRE(camera);

    const Entity entity = Level.CreateEntity("Entity");
    entity.Emplace<LightComponent>();

    const std::string text = component_values::Write(*light, entity, Assets.Database());

    CHECK(component_values::TypeOfText(text, Assets.Types()) == light);
    CHECK(component_values::TypeOfText(text, Assets.Types()) != camera);

    const LogCounter errors(LogLevel::Error, "");
    CHECK_FALSE(component_values::TypeOfText("", Assets.Types()));
    CHECK_FALSE(component_values::TypeOfText("some text", Assets.Types()));
    CHECK_FALSE(component_values::TypeOfText(scene_fragments::Write(std::vector<ConstEntity>{ entity }, Assets), Assets.Types()));
    CHECK_FALSE(component_values::TypeOfText(R"({ "crimson": "component", "type": "nope", "values": {} })", Assets.Types()));
    CHECK_FALSE(component_values::TypeOfText(R"({ "crimson": "component", "type": "mesh", "values": {} })", Assets.Types()));
    CHECK_FALSE(Paste("some text", entity, Level, Assets));

    // An entity without that component has nothing to write
    CHECK(component_values::Write(*camera, entity, Assets.Database()).empty());
    CHECK(errors.Count() == 0);
}

TEST_CASE_METHOD(Fixture, "A copy of the root is pasted as an ordinary entity, with all that is under it", "[scene fragment]")
{
    const Entity root = Level.GetRoot();
    root.Emplace<LightComponent>(LightComponent{ .Intensity = 4.0f });
    root.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });
    const Entity child = Level.CreateEntity("Child");
    Level.CreateEntity("Grandchild", child);

    const std::vector<ConstEntity> selected{ root };
    const std::string text = scene_fragments::Write(selected, Assets);

    // Under what it is a copy of, where the original is in the world
    const std::vector<Entity> made = scene_fragments::Paste(text, Level, root, 1, Assets, SceneID{});
    REQUIRE(made.size() == 1);

    CHECK(UnderRoot(Level) == std::vector{ child.GetRaw(), made[0].GetRaw() });
    CHECK(IdOf(made[0]) != IdOf(root));
    CHECK(made[0].Get<LightComponent>().Intensity == 4.0f);
    CheckNear(made[0].Get<WorldTransformComponent>().Matrix, root.Get<WorldTransformComponent>().Matrix);

    REQUIRE(ChildrenOf(made[0]).size() == 1);
    CHECK(ChildrenOf(Child(Level, made[0], 0)).size() == 1);

    // There is no room next to it for a duplicate
    CHECK(scene_fragments::Duplicate(Level, selected, Assets, SceneID{}).empty());
    CHECK(UnderRoot(Level).size() == 2);
}

TEST_CASE_METHOD(InstanceReferences, "A copied instance keeps what its scene says, also a reference to nothing", "[scene fragment]")
{
    const std::string nothing = "00000000-0000-4000-8000-0000000000ee";
    const std::string root = "00000000-0000-4000-8000-0000000000f1";
    Temp.Write("lost.scene", SceneOf(R"({ "id": ")" + root + R"(", "follower": { "target": ")" + nothing + R"(" } })"));
    Assets.Refresh();

    const SceneID lost = Assets.Load<SceneAsset>("lost.scene");
    const Entity instance = CreateSceneInstance(lost, Level.GetRoot(), Assets, {});
    REQUIRE(Target(instance) == InstancedEntityId(IdOf(instance), EntityID::FromString(root), EntityID::FromString(nothing)));

    const std::vector<ConstEntity> selected{ instance };
    const std::vector<Entity> made = scene_fragments::Duplicate(Level, selected, Assets, SceneID{});
    REQUIRE(made.size() == 1);

    // As expanding it when the scene is opened gives
    CHECK(Target(made[0]) == InstancedEntityId(IdOf(made[0]), EntityID::FromString(root), EntityID::FromString(nothing)));
}
