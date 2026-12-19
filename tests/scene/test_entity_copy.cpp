#include <catch2/catch_test_macros.hpp>

#include <iterator>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/types/type_builder.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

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
            lamp.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 2.0f, 3.0f);
            lamp.AddComponent<LightComponent>(LightComponent{ .Intensity = 3.0f });
            return lamp;
        }

        Entity Child(Scene& scene, Entity parent, size_t index) { return scene.GetEntity(parent.GetComponent<RelationshipComponent>().Children.at(index)); }
    };
}

TEST_CASE_METHOD(Fixture, "A copy keeps the id, name, active and components, and children when asked", "[entity copy]")
{
    const TypeRegistration* health = Runtime.Types().RegisterRuntimeComponent("health", "Health").Field("max", "Max", int32_t{ 3 }).Type();
    REQUIRE(health);

    health->Component->Add(Lamp);
    std::get<int32_t>(static_cast<RuntimeComponent*>(health->Component->Get(Lamp))->Values[0]) = 9;

    Lamp.GetComponent<NameComponent>().Active = false;
    Lamp.GetRegistry().emplace<UnknownComponents>(Lamp.GetHandle(), UnknownComponents{ { { "script", R"({ "a": 1 })" } } });

    const Entity bulb = Source.CreateEntity("Bulb", Lamp);
    bulb.AddComponent<CameraComponent>();

    SECTION("Without its children")
    {
        const Entity copy = CopyEntity(Lamp, Target.Entities(), {}, Components, false);

        CHECK(copy.GetComponent<NameComponent>().Id == Lamp.GetComponent<NameComponent>().Id);
        CHECK(copy.GetComponent<NameComponent>().Name == "Lamp");
        CHECK_FALSE(copy.GetComponent<NameComponent>().Active);
        CHECK(copy.GetComponent<LightComponent>() == Lamp.GetComponent<LightComponent>());
        CHECK(copy.GetComponent<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
        CHECK(std::get<int32_t>(static_cast<RuntimeComponent*>(health->Component->Get(copy))->Values[0]) == 9);
        CHECK(copy.GetComponent<UnknownComponents>().Components == Lamp.GetComponent<UnknownComponents>().Components);
        CHECK(copy.GetComponent<RelationshipComponent>().Children.empty());

        CHECK(SameEntity(Lamp, copy, Components));
    }

    SECTION("With them, under a parent of the other scene")
    {
        const Entity parent = Target.CreateEntity("Parent");
        const Entity copy = CopyEntity(Lamp, Target.Entities(), parent, Components, true);

        CHECK(copy.GetComponent<RelationshipComponent>().Parent == parent.GetHandle());
        REQUIRE(copy.GetComponent<RelationshipComponent>().Children.size() == 1);

        const Entity copiedBulb = Child(Target, copy, 0);
        CHECK(copiedBulb.GetComponent<NameComponent>().Id == bulb.GetComponent<NameComponent>().Id);
        CHECK(copiedBulb.HasComponent<CameraComponent>());
    }
}

TEST_CASE_METHOD(Fixture, "Copying from entities that are only read adds no pools to them", "[entity copy]")
{
    REQUIRE(Runtime.Types().RegisterRuntimeComponent("health", "Health").Field("max", "Max", int32_t{ 3 }).Type());

    const Scene& source = Source;
    const auto pools = [&] { return std::ranges::distance(source.GetRegistry().storage()); };
    const auto before = pools();

    const Entity copy = CopyEntity(source.Entities(), Lamp.GetHandle(), Target.Entities(), {}, Components, true);

    CHECK(copy.GetComponent<LightComponent>() == Lamp.GetComponent<LightComponent>());
    CHECK(pools() == before);
}

TEST_CASE_METHOD(Fixture, "Renewing ids gives every entity one of its own, and says which was which", "[entity copy]")
{
    const Entity bulb = Source.CreateEntity("Bulb", Lamp);
    const EntityID lampId = Lamp.GetComponent<NameComponent>().Id;
    const EntityID bulbId = bulb.GetComponent<NameComponent>().Id;

    const auto renamed = RenewEntityIds(Source.Entities());

    REQUIRE(renamed.size() == 2);
    CHECK(Lamp.GetComponent<NameComponent>().Id == renamed.at(lampId));
    CHECK(bulb.GetComponent<NameComponent>().Id == renamed.at(bulbId));
    CHECK(renamed.at(lampId) != lampId);
    CHECK(renamed.at(bulbId) != bulbId);
    CHECK(renamed.at(lampId) != renamed.at(bulbId));
}

TEST_CASE_METHOD(Fixture, "Overwriting an entity removes the components the source lacks", "[entity copy]")
{
    const Entity other = Target.CreateEntity("Other");
    other.AddComponent<CameraComponent>();
    other.AddComponent<LightComponent>(LightComponent{ .Intensity = 9.0f });
    other.GetComponent<TransformComponent>().Position = glm::vec3(8.0f);

    const EntityID id = other.GetComponent<NameComponent>().Id;

    OverwriteEntity(Lamp, other, Components);

    CHECK(other.GetComponent<NameComponent>().Name == "Lamp");
    CHECK(other.GetComponent<NameComponent>().Id == id);
    CHECK(other.GetComponent<LightComponent>().Intensity == 3.0f);
    CHECK(other.GetComponent<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK_FALSE(other.HasComponent<CameraComponent>());
}

TEST_CASE_METHOD(Fixture, "Entities are the same by their fields, and not by what is worked out from them", "[entity copy]")
{
    const Entity copy = CopyEntity(Lamp, Target.Entities(), {}, Components, false);
    REQUIRE(SameEntity(Lamp, copy, Components));

    SECTION("The world transform and whether it is active in the hierarchy don't count")
    {
        copy.GetComponent<TransformComponent>().World = glm::mat4(2.0f);
        copy.GetComponent<TransformComponent>().ActiveInHierarchy = false;

        CHECK(SameEntity(Lamp, copy, Components));
    }

    SECTION("A field that changed does")
    {
        copy.GetComponent<LightComponent>().Intensity = 4.0f;
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
    }

    SECTION("So does the name, being active, a component that is added and an unknown one")
    {
        copy.GetComponent<NameComponent>().Name = "Renamed";
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
        copy.GetComponent<NameComponent>().Name = "Lamp";

        copy.GetComponent<NameComponent>().Active = false;
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
        copy.GetComponent<NameComponent>().Active = true;

        copy.AddComponent<CameraComponent>();
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
        copy.RemoveComponent<CameraComponent>();

        copy.GetRegistry().emplace<UnknownComponents>(copy.GetHandle());
        copy.GetComponent<UnknownComponents>().Components.push_back({ "x", "{}" });
        CHECK_FALSE(SameEntity(Lamp, copy, Components));
    }

    SECTION("Children aren't looked at")
    {
        Target.CreateEntity("Child", copy);
        CHECK(SameEntity(Lamp, copy, Components));
    }
}
