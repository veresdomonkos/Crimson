#include <catch2/catch_test_macros.hpp>

#include <iterator>
#include <optional>

#include <nlohmann/json.hpp>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/types/type_builder.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "scene_internal.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::TempFolder;

namespace
{
    struct Fixture
    {
        TempFolder Temp;
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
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

        // The health component's max of an entity, as the file would have it
        int32_t Max(const TypeInfo& health, Entity entity) const
        {
            const DocumentContext context = Assets.Context();
            const std::optional<nlohmann::ordered_json> written = health.FindField("max")->Write(entity.Find(health), &context);
            REQUIRE(written);
            return written->get<int32_t>();
        }

        void SetMax(const TypeInfo& health, Entity entity, int32_t value) const
        {
            const DocumentContext context = Assets.Context();
            entity.Patch(health, [&](MutAnyPtr component)
            {
                health.FindField("max")->Read(value, component, FieldReadContext{ &context, "test", "max" });
            });
        }

        Entity Child(Scene& scene, Entity parent, size_t index) { return scene.GetEntity(parent.Get<RelationshipComponent>().Children.at(index)); }
    };
}

TEST_CASE_METHOD(Fixture, "A copy keeps the id, name, active and components, and children when asked", "[entity copy]")
{
    const TypeInfo* health = RegisterRuntimeComponent(Runtime.Types(), "health", "Health").Field("max", "Max", int32_t{ 3 }).Type();
    REQUIRE(health);

    Lamp.Emplace(*health);
    SetMax(*health, Lamp, 9);

    Lamp.Emplace<InactiveComponent>();
    SceneInternal::Registry(*Lamp.GetEntities()).emplace<UnknownComponents>(Lamp.GetRaw(), UnknownComponents{ { { "script", R"({ "a": 1 })" } } });

    const Entity bulb = Source.CreateEntity("Bulb", Lamp);
    bulb.Emplace<CameraComponent>();

    SECTION("Without its children")
    {
        const Entity copy = CopyEntity(Lamp, Target.Entities(), {}, Components, false);

        CHECK(copy.Get<IdComponent>().Id == Lamp.Get<IdComponent>().Id);
        CHECK(copy.Get<NameComponent>().Name == "Lamp");
        CHECK(copy.Has<InactiveComponent>());
        CHECK(copy.Get<LightComponent>() == Lamp.Get<LightComponent>());
        CHECK(copy.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
        CHECK(Max(*health, copy) == 9);
        CHECK(copy.Get<UnknownComponents>().Components == Lamp.Get<UnknownComponents>().Components);
        CHECK(copy.Get<RelationshipComponent>().Children.empty());

        CHECK(SameEntity(Lamp, copy, Components));
    }

    SECTION("With them, under a parent of the other scene")
    {
        const Entity parent = Target.CreateEntity("Parent");
        const Entity copy = CopyEntity(Lamp, Target.Entities(), parent, Components, true);

        CHECK(copy.Get<RelationshipComponent>().Parent == parent.GetRaw());
        REQUIRE(copy.Get<RelationshipComponent>().Children.size() == 1);

        const Entity copiedBulb = Child(Target, copy, 0);
        CHECK(copiedBulb.Get<IdComponent>().Id == bulb.Get<IdComponent>().Id);
        CHECK(copiedBulb.Has<CameraComponent>());
    }
}

TEST_CASE_METHOD(Fixture, "An entity without a name copies without one, and the id of a copy is the source's", "[entity copy]")
{
    const Entity unnamed = Source.Entities().Create(EntityID::Generate(), Entity{});
    unnamed.Emplace<InactiveComponent>();

    const Entity copy = CopyEntity(unnamed, Target.Entities(), {}, Components, false);

    CHECK(copy.Get<IdComponent>().Id == unnamed.Get<IdComponent>().Id);
    CHECK_FALSE(copy.Has<NameComponent>());
    CHECK(copy.Has<InactiveComponent>());
    CHECK(SameEntity(unnamed, copy, Components));
}

TEST_CASE_METHOD(Fixture, "Copying from entities that are only read adds no pools to them", "[entity copy]")
{
    REQUIRE(RegisterRuntimeComponent(Runtime.Types(), "health", "Health").Field("max", "Max", int32_t{ 3 }).Type());

    const Scene& source = Source;
    const auto pools = [&] { return std::ranges::distance(SceneInternal::Registry(source.Entities()).storage()); };
    const auto before = pools();

    const Entity copy = CopyEntity(source.Entities(), Lamp.GetRaw(), Target.Entities(), {}, Components, true);

    CHECK(copy.Get<LightComponent>() == Lamp.Get<LightComponent>());
    CHECK(pools() == before);
}

TEST_CASE_METHOD(Fixture, "Renewing ids gives every entity one of its own, and says which was which", "[entity copy]")
{
    const Entity bulb = Source.CreateEntity("Bulb", Lamp);
    const EntityID lampId = Lamp.Get<IdComponent>().Id;
    const EntityID bulbId = bulb.Get<IdComponent>().Id;

    const auto renamed = RenewEntityIds(Source.Entities());

    REQUIRE(renamed.size() == 2);
    CHECK(Lamp.Get<IdComponent>().Id == renamed.at(lampId));
    CHECK(bulb.Get<IdComponent>().Id == renamed.at(bulbId));
    CHECK(renamed.at(lampId) != lampId);
    CHECK(renamed.at(bulbId) != bulbId);
    CHECK(renamed.at(lampId) != renamed.at(bulbId));
}

TEST_CASE_METHOD(Fixture, "Overwriting an entity removes the components the source lacks", "[entity copy]")
{
    const Entity other = Target.CreateEntity("Other");
    other.Emplace<CameraComponent>();
    other.Emplace<LightComponent>(LightComponent{ .Intensity = 9.0f });
    other.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(8.0f); });

    const EntityID id = other.Get<IdComponent>().Id;

    OverwriteEntity(Lamp, other, Components);

    CHECK(other.Get<NameComponent>().Name == "Lamp");
    CHECK(other.Get<IdComponent>().Id == id);
    CHECK(other.Get<LightComponent>().Intensity == 3.0f);
    CHECK(other.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK_FALSE(other.Has<CameraComponent>());
}

TEST_CASE_METHOD(Fixture, "Overwriting with an entity that has no name or tag leaves the target without them", "[entity copy]")
{
    const Entity bare = Source.Entities().Create(EntityID::Generate(), Entity{});
    const Entity other = Target.CreateEntity("Other");
    other.Emplace<InactiveComponent>();

    OverwriteEntity(bare, other, Components);

    CHECK_FALSE(other.Has<NameComponent>());
    CHECK_FALSE(other.Has<InactiveComponent>());
}

TEST_CASE_METHOD(Fixture, "Entities are the same by their fields, and not by what is worked out from them", "[entity copy]")
{
    const Entity copy = CopyEntity(Lamp, Target.Entities(), {}, Components, false);
    REQUIRE(SameEntity(Lamp, copy, Components));

    SECTION("The world transform and whether it is active in the hierarchy don't count")
    {
        copy.Patch<TransformComponent>([&](TransformComponent& c) { c.World = glm::mat4(2.0f); });
        copy.Patch<TransformComponent>([&](TransformComponent& c) { c.ActiveInHierarchy = false; });

        CHECK(SameEntity(Lamp, copy, Components));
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
