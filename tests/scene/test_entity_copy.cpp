#include <catch2/catch_test_macros.hpp>

#include <iterator>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_types.hpp>
#include <crimson/reflection/type_builder.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "scene_internal.hpp"
#include "support/script_types.hpp"
#include "support/same_entity.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::SameEntity;
using crimson::tests::RegisterScriptComponent;
using crimson::tests::ScriptValue;
using crimson::tests::SetScriptValue;
using crimson::tests::TempFolder;

namespace
{
    struct Fixture
    {
        TempFolder Temp;
        ProjectRuntime Runtime{ GetEngineResources(), RegisterSceneTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        const TypeRegistry& Components = Runtime.Types();
        Scene Source;
        Scene Target;

        Entity Lamp = MakeLamp();

        Entity MakeLamp()
        {
            const Entity lamp = Source.CreateEntity("Lamp");
            lamp.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });
            lamp.Emplace<LightComponent>(LightComponent{ .Intensity = 3.0f });
            return lamp;
        }

        // The health component's max of an entity
        static int32_t Max(const TypeInfo& health, Entity entity) { return ScriptValue<int32_t>(entity, health, "max"); }
        static void SetMax(const TypeInfo& health, Entity entity, int32_t value) { SetScriptValue<int32_t>(entity, health, "max", value); }

        Entity Child(Scene& scene, Entity parent, size_t index) { return scene.GetEntity(parent.Get<RelationshipComponent>().Children.at(index)); }
    };
}

TEST_CASE_METHOD(Fixture, "A copy keeps the id, name, active and components, and children when asked", "[entity copy]")
{
    const TypeInfo* health = RegisterScriptComponent(Runtime.Types(), "health", "Health", { { "max", "Max", int32_t{ 3 } } });
    REQUIRE(health);

    Lamp.Emplace(*health);
    SetMax(*health, Lamp, 9);

    Lamp.Emplace<InactiveComponent>();
    SceneInternal::Registry(*Lamp.GetEntities()).emplace<UnknownComponents>(Lamp.GetRaw(), UnknownComponents{ { { "script", R"({ "a": 1 })" } } });

    const Entity bulb = Source.CreateEntity("Bulb", Lamp);
    bulb.Emplace<CameraComponent>();

    SECTION("Alone, with the id it is given")
    {
        const EntityID id = EntityID::Generate();
        CHECK(CopyEntityAlone(Lamp, id, Target.Entities(), Target.GetRoot(), Components).Get<IdComponent>().Id == id);

        const Entity copy = CopyEntityAlone(Lamp, Lamp.Get<IdComponent>().Id, Target.Entities(), Target.GetRoot(), Components);

        CHECK(copy.Get<NameComponent>().Name == "Lamp");
        CHECK(copy.Has<InactiveComponent>());
        CHECK(copy.Get<LightComponent>() == Lamp.Get<LightComponent>());
        CHECK(copy.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
        CHECK(Max(*health, copy) == 9);
        CHECK(copy.Get<UnknownComponents>().Components == Lamp.Get<UnknownComponents>().Components);
        CHECK(copy.Get<RelationshipComponent>().Children.empty());

        CHECK(SameEntity(Lamp, copy, Components));
    }

    SECTION("With its children, under a parent of the other scene")
    {
        const Entity parent = Target.CreateEntity("Parent");
        const Entity copy = CopyEntity(Lamp, Target.Entities(), parent, Components);

        CHECK(copy.Get<RelationshipComponent>().Parent == parent.GetRaw());
        REQUIRE(copy.Get<RelationshipComponent>().Children.size() == 1);

        const Entity copiedBulb = Child(Target, copy, 0);
        CHECK(copiedBulb.Get<IdComponent>().Id == bulb.Get<IdComponent>().Id);
        CHECK(copiedBulb.Has<CameraComponent>());
    }
}

TEST_CASE_METHOD(Fixture, "An entity without a name copies without one, and the id of a copy is the source's", "[entity copy]")
{
    const Entity unnamed = Source.Entities().Create(EntityID::Generate(), Source.Entities().GetRoot());
    unnamed.Emplace<InactiveComponent>();

    const Entity copy = CopyEntity(unnamed, Target.Entities(), Target.GetRoot(), Components);

    CHECK(copy.Get<IdComponent>().Id == unnamed.Get<IdComponent>().Id);
    CHECK_FALSE(copy.Has<NameComponent>());
    CHECK(copy.Has<InactiveComponent>());
    CHECK(SameEntity(unnamed, copy, Components));
}

TEST_CASE_METHOD(Fixture, "Copying from entities that are only read adds no pools to them", "[entity copy]")
{
    REQUIRE(RegisterScriptComponent(Runtime.Types(), "health", "Health", { { "max", "Max", int32_t{ 3 } } }));

    const Scene& source = Source;
    const auto pools = [&] { return std::ranges::distance(SceneInternal::Registry(source.Entities()).storage()); };
    const auto before = pools();

    const Entity copy = CopyEntity(source.GetEntity(Lamp.GetRaw()), Target.Entities(), Target.GetRoot(), Components);

    CHECK(copy.Get<LightComponent>() == Lamp.Get<LightComponent>());
    CHECK(pools() == before);
}

TEST_CASE_METHOD(Fixture, "Renewing ids gives every entity one of its own, says which was which, and entities are found by the new ones", "[entity copy]")
{
    const Entity bulb = Source.CreateEntity("Bulb", Lamp);
    const EntityID lampId = Lamp.Get<IdComponent>().Id;
    const EntityID bulbId = bulb.Get<IdComponent>().Id;

    const auto renamed = Source.Entities().RenewIds();

    CHECK_FALSE(Source.FindEntity(lampId));
    CHECK(Source.FindEntity(Lamp.Get<IdComponent>().Id) == Lamp);
    CHECK(Source.FindEntity(bulb.Get<IdComponent>().Id) == bulb);

    REQUIRE(renamed.size() == 3); // with the root
    CHECK(Lamp.Get<IdComponent>().Id == renamed.at(lampId));
    CHECK(bulb.Get<IdComponent>().Id == renamed.at(bulbId));
    CHECK(renamed.at(lampId) != lampId);
    CHECK(renamed.at(bulbId) != bulbId);
    CHECK(renamed.at(lampId) != renamed.at(bulbId));
}

TEST_CASE_METHOD(Fixture, "Entities are the same by their fields, and not by what is worked out from them", "[entity copy]")
{
    const Entity copy = CopyEntity(Lamp, Target.Entities(), Target.GetRoot(), Components);
    REQUIRE(SameEntity(Lamp, copy, Components));

    SECTION("The world transform and whether it is active in the hierarchy don't count")
    {
        STATIC_REQUIRE(!AuthoredComponent<WorldTransformComponent>);
        STATIC_REQUIRE(!AuthoredComponent<InactiveInHierarchyComponent>);

        const Entity parent = Target.CreateEntity("Parent");
        parent.Emplace<InactiveComponent>();
        parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Scale = glm::vec3(2.0f); });
        const Entity under = CopyEntity(Lamp, Target.Entities(), parent, Components);

        CHECK(under.Get<WorldTransformComponent>().Matrix != Lamp.Get<WorldTransformComponent>().Matrix);
        CHECK(under.Has<InactiveInHierarchyComponent>());
        CHECK(SameEntity(Lamp, under, Components));
    }

    SECTION("A field that changed does")
    {
        copy.Patch<LightComponent>([&](LightComponent& c) { c.Intensity = 4.0f; });
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
    }

    SECTION("So does the name, being active, a component that is added and an unknown one")
    {
        copy.Patch<NameComponent>([&](NameComponent& c) { c.Name = "Renamed"; });
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
        copy.Patch<NameComponent>([&](NameComponent& c) { c.Name = "Lamp"; });

        copy.Emplace<InactiveComponent>();
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
        copy.Remove<InactiveComponent>();

        copy.Remove<NameComponent>();
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
        copy.Emplace<NameComponent>("Lamp");

        copy.Emplace<CameraComponent>();
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
        copy.Remove<CameraComponent>();

        SceneInternal::Registry(*copy.GetEntities()).emplace<UnknownComponents>(copy.GetRaw()).Components.push_back({ "x", "{}" });
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
    }

    SECTION("Children aren't looked at")
    {
        Target.CreateEntity("Child", copy);
        CHECK(SameEntity(Lamp, copy, Components));
    }
}
