#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/assets/material.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_registry.hpp>
#include <crimson/scene/entity_copy.hpp>

#include "support/asset_loading.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
    // Apart from the fixture, so the files are there before the asset manager looks
    struct ProjectFiles
    {
        TempFolder Temp;

        ProjectFiles()
        {
            Temp.Write("thing.obj", "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n");
            Temp.Write("thing.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");
            Temp.Write("two.obj", "mtllib two.mtl\nv 0 0 0\nv 1 0 0\nv 0 2 0\nv 0 0 1\nusemtl stone\nf 1 2 3\nusemtl wood\nf 1 2 4\n");
            Temp.Write("two.mtl", "newmtl stone\nnewmtl wood\n");
        }
    };

    struct Fixture : ProjectFiles
    {
        AssetManager Assets{ Temp.Path() };
        ComponentRegistry& Registry = Assets.Components();
        Scene World;
        Entity Thing = World.CreateEntity("Thing");

        Fixture() { LoadAll(Assets); }

        const ComponentType& Type(std::string_view id) const
        {
            const ComponentType* type = Registry.Find(id);
            REQUIRE(type);
            return *type;
        }

        static const FieldInfo& Field(const ComponentType& type, std::string_view key)
        {
            const std::optional<size_t> index = type.FindField(key);
            REQUIRE(index);
            return type.Fields[*index];
        }

        // What a field writes for a component
        [[nodiscard]] nlohmann::ordered_json Written(const ComponentType& type, std::string_view key, const void* component) const
        {
            const std::optional<nlohmann::ordered_json> written = Field(type, key).Write(component, Assets.Context());
            REQUIRE(written);
            return *written;
        }

        // Reads a value into a component as a file would
        void Read(const ComponentType& type, std::string_view key, const nlohmann::ordered_json& value, void* component) const
        {
            Field(type, key).Read(value, component, FieldReadContext{ Assets.Context(), "test", key });
        }
    };

    // One member of every kind there is a field for
    struct Probe
    {
        bool Flag = true;
        int32_t Count = 4;
        float Amount = 2.5f;
        glm::vec3 Offset{ 1.0f, 2.0f, 3.0f };
        std::string Title = "probe";
        Color Tint{ glm::vec3(0.5f) };
        LightType Kind = LightType::Spot;
        MeshID Mesh;
        std::vector<MaterialID> Materials;
    };

    // The widgets of a test, which only note which of them were asked for what
    struct Recording
    {
        std::vector<std::string> Labels;
        std::vector<AssetID> Empties;
        const AssetManager* Assets = nullptr;

        [[nodiscard]] FieldWidgets Widgets()
        {
            FieldWidgets widgets;
            widgets.Assets = Assets;

            widgets.Asset = [this](std::string_view label, AssetID&, AssetType, AssetID empty, AssetID, bool)
            {
                Labels.emplace_back(label);
                Empties.push_back(empty);
                return false;
            };

            widgets.Entry = [](size_t, const std::function<bool()>& draw) { return draw(); };
            widgets.List = [](std::string_view, size_t, const std::function<bool()>& entries) { return entries(); };
            return widgets;
        }
    };
}

TEST_CASE_METHOD(Fixture, "The engine's components are registered in the order they are saved in", "[components]")
{
    REQUIRE(Registry.Types().size() >= 4);
    CHECK(Registry.Types()[0].Id == "transform");
    CHECK(Registry.Types()[1].Id == "light");
    CHECK(Registry.Types()[2].Id == "camera");
    CHECK(Registry.Types()[3].Id == "meshRenderer");

    CHECK(Type("transform").InlineInFile);
    CHECK_FALSE(Type("transform").Addable);
    CHECK(Type("light").Addable);
    CHECK_FALSE(Registry.Find("nothing"));
}

TEST_CASE_METHOD(Fixture, "A native component's fields go through its members", "[components]")
{
    const ComponentType& light = Type("light");

    SECTION("They are written as the member says")
    {
        const LightComponent component{ .Type = LightType::Spot, .Intensity = 4.0f };

        CHECK(Written(light, "type", &component) == "spot");
        CHECK(Written(light, "intensity", &component) == 4.0);
        CHECK(Written(light, "color", &component) == nlohmann::ordered_json::array({ 1.0, 1.0, 1.0 }));
    }

    SECTION("Reading them changes the component")
    {
        LightComponent component;

        Read(light, "intensity", 7.0, &component);
        Read(light, "type", "directional", &component);
        Read(light, "color", nlohmann::ordered_json::array({ 0.5, 0.25, 1.0 }), &component);

        CHECK(component.Intensity == 7.0f);
        CHECK(component.Type == LightType::Directional);
        CHECK(component.Color == Color{ glm::vec3(0.5f, 0.25f, 1.0f) });
    }

    SECTION("An enum's keys are in the order of its values")
    {
        CHECK(EnumNames<LightType>::Values[static_cast<size_t>(LightType::Spot)].Key == "spot");
        CHECK(EnumNames<LightType>::Values[static_cast<size_t>(LightType::Directional)].Label == "Directional");

        // A key it doesn't know keeps the default, with a warning
        LightComponent component;
        Read(light, "type", "laser", &component);
        CHECK(component.Type == LightType::Point);
    }

    SECTION("Some only mean something with the others' values")
    {
        const LightComponent directional{ .Type = LightType::Directional };
        const LightComponent spot{ .Type = LightType::Spot };

        CHECK_FALSE(Field(light, "range").Visible(&directional));
        CHECK(Field(light, "range").Visible(&spot));
        CHECK(Field(light, "innerCone").Visible(&spot));
        CHECK_FALSE(Field(light, "intensity").Visible);
    }

    SECTION("A component's fields compare, and others' don't")
    {
        const LightComponent a{ .Intensity = 1.0f };
        const LightComponent b{ .Intensity = 2.0f };

        const FieldInfo& intensity = Field(light, "intensity");
        REQUIRE(intensity.Equal);
        CHECK(intensity.Equal(&a, &a));
        CHECK_FALSE(intensity.Equal(&a, &b));
        CHECK(Field(light, "range").Equal(&a, &b));
    }

    SECTION("Assigning a field keeps the component consistent")
    {
        Thing.AddComponent<LightComponent>(LightComponent{ .InnerConeDegrees = 50.0f, .OuterConeDegrees = 30.0f });

        AssignField(light, *light.FindField("innerCone"), Thing, Assets);

        CHECK(Thing.GetComponent<LightComponent>().InnerConeDegrees == 30.0f);
    }
}

TEST_CASE_METHOD(Fixture, "Asset fields keep their asset's type", "[components]")
{
    const ComponentType& renderer = Type("meshRenderer");
    const MeshID mesh = Assets.Database().Find<Mesh>("thing.obj");
    const MaterialID material = Assets.Database().Find<Material>("thing.mat");
    REQUIRE(mesh);
    REQUIRE(material);

    REQUIRE(Field(renderer, "mesh").Drop);
    REQUIRE(Field(renderer, "materials").Drop);
    CHECK(Field(renderer, "mesh").Drop->Type.Is<Mesh>());
    CHECK(Field(renderer, "materials").Drop->Type.Is<Material>());

    MeshRendererComponent component;

    Read(renderer, "mesh", asset_references::Write(Assets.Database(), mesh), &component);
    Read(renderer, "materials", nlohmann::ordered_json::array({ asset_references::Write(Assets.Database(), material), asset_references::Write(Assets.Database(), mesh) }), &component);

    CHECK(component.MeshAsset == mesh);

    // A mesh isn't a material, so that slot is left empty
    REQUIRE(component.MaterialAssets.size() == 2);
    CHECK(component.MaterialAssets[0] == material);
    CHECK_FALSE(component.MaterialAssets[1]);
}

TEST_CASE_METHOD(Fixture, "A component is added, found and removed through its type", "[components]")
{
    const ComponentType& light = Type("light");

    CHECK_FALSE(light.Has(Thing));
    CHECK_FALSE(light.Get(Thing));

    light.Add(Thing);
    CHECK(light.Has(Thing));
    CHECK(light.Get(Thing) == Thing.TryGetComponent<LightComponent>());
    CHECK(light.Peek(World.GetRegistry(), Thing.GetHandle()) == light.Get(Thing));

    light.Remove(Thing);
    CHECK_FALSE(Thing.HasComponent<LightComponent>());
    CHECK_FALSE(light.Peek(World.GetRegistry(), Thing.GetHandle()));
}

TEST_CASE_METHOD(Fixture, "A component can be registered from data, with no C++ type", "[components]")
{
    RuntimeComponentBuilder builder = Registry.RegisterRuntime("health", "Health");
    builder.Field("max", "Max", int32_t{ 3 })
           .Field("regen", "Regen", 0.5f)
           .Field("tag", "Tag", std::string("none"))
           .Field("tint", "Tint", Color{ glm::vec3(0.25f) })
           .Field("owner", "Owner", EntityID{});

    const ComponentType* health = builder.Type();
    REQUIRE(health);
    CHECK(Registry.Find("health") == health);
    CHECK(health->NativeType == 0);
    REQUIRE(health->Fields.size() == 5);

    SECTION("It is added with its initial values, edited and removed")
    {
        CHECK_FALSE(health->Has(Thing));
        health->Add(Thing);
        REQUIRE(health->Has(Thing));

        CHECK(Written(*health, "max", health->Get(Thing)) == 3);
        CHECK(Written(*health, "regen", health->Get(Thing)) == 0.5);
        CHECK(Written(*health, "tag", health->Get(Thing)) == "none");

        Read(*health, "max", 10, health->Get(Thing));
        Read(*health, "tag", "boss", health->Get(Thing));

        CHECK(Written(*health, "max", health->Get(Thing)) == 10);
        CHECK(Written(*health, "tag", health->Get(Thing)) == "boss");

        health->Remove(Thing);
        CHECK_FALSE(health->Has(Thing));
    }

    SECTION("Each entity has its own values, which go with it")
    {
        const Entity other = World.CreateEntity("Other");
        health->Add(Thing);
        health->Add(other);

        Read(*health, "max", 7, health->Get(other));
        CHECK(Written(*health, "max", health->Get(Thing)) == 3);
        CHECK(Written(*health, "max", health->Get(other)) == 7);

        World.DestroyEntity(other);
        CHECK(health->Has(Thing));
    }

    SECTION("It is copied and compared like any other")
    {
        const Entity other = World.CreateEntity("Other");
        health->Add(Thing);
        Read(*health, "max", 12, health->Get(Thing));

        CHECK(health->Equal(World.GetRegistry(), Thing.GetHandle(), World.GetRegistry(), Thing.GetHandle()));
        CHECK_FALSE(health->Equal(World.GetRegistry(), Thing.GetHandle(), World.GetRegistry(), other.GetHandle()));

        CopyComponent(*health, Thing, other);
        REQUIRE(health->Has(other));
        CHECK(Written(*health, "max", health->Get(other)) == 12);
        CHECK(health->Equal(World.GetRegistry(), Thing.GetHandle(), World.GetRegistry(), other.GetHandle()));

        // Copying over one that is there replaces it
        Read(*health, "max", 1, health->Get(other));
        CopyComponent(*health, Thing, other);
        CHECK(Written(*health, "max", health->Get(other)) == 12);
    }

    SECTION("Its id can't be taken twice")
    {
        const LogCounter errors(LogLevel::Error, "health");

        RuntimeComponentBuilder another = Registry.RegisterRuntime("health", "Another");
        CHECK_FALSE(another.Type());
        CHECK(errors.Count() == 1);

        // Fields given to it go nowhere
        another.Field("max", "Max", int32_t{ 1 });
        CHECK(Registry.Find("health")->Name == "Health");
        CHECK(Registry.Find("health")->Fields.size() == 5);
    }
}

TEST_CASE_METHOD(Fixture, "A field's hook runs when the editor assigns it, and not when it is only read", "[components]")
{
    int assigned = 0;

    Registry.Register<Probe>("probe", "Probe")
        .Field("count", "Count", &Probe::Count)
        .Field("amount", "Amount", &Probe::Amount)
        .WhenAssigned(&Probe::Count, [&assigned](Probe& probe, const AssetManager&) { ++assigned; probe.Amount = 9.0f; });

    const ComponentType& probe = Type("probe");
    probe.Add(Thing);

    SECTION("Reading a file doesn't run it")
    {
        Read(probe, "count", 6, probe.Get(Thing));
        CHECK(assigned == 0);
    }

    SECTION("Assigning does, and the hook sets other fields too")
    {
        Read(probe, "count", 9, probe.Get(Thing));
        AssignField(probe, *probe.FindField("count"), Thing, Assets);

        CHECK(assigned == 1);
        CHECK(static_cast<const Probe*>(probe.Get(Thing))->Amount == 9.0f);
    }

    SECTION("A field with no hook is only constrained")
    {
        AssignField(probe, *probe.FindField("amount"), Thing, Assets);
        CHECK(assigned == 0);
    }
}

TEST_CASE_METHOD(Fixture, "A component is copied from one entity to another", "[components]")
{
    const Entity other = World.CreateEntity("Other");
    Thing.AddComponent<LightComponent>(LightComponent{ .Color = Color{ glm::vec3(1.0f, 0.0f, 0.0f) }, .Intensity = 2.5f });

    CopyComponent(Type("light"), Thing, other);

    REQUIRE(other.HasComponent<LightComponent>());
    CHECK(other.GetComponent<LightComponent>() == Thing.GetComponent<LightComponent>());
    CHECK(Type("light").Equal(World.GetRegistry(), Thing.GetHandle(), World.GetRegistry(), other.GetHandle()));

    other.GetComponent<LightComponent>().Intensity = 1.0f;
    CHECK_FALSE(Type("light").Equal(World.GetRegistry(), Thing.GetHandle(), World.GetRegistry(), other.GetHandle()));

    SECTION("Not when the first one doesn't have it")
    {
        CopyComponent(Type("meshRenderer"), Thing, other);
        CHECK_FALSE(other.HasComponent<MeshRendererComponent>());

        // Neither has one, which is the same
        CHECK(Type("meshRenderer").Equal(World.GetRegistry(), Thing.GetHandle(), World.GetRegistry(), other.GetHandle()));
    }
}

TEST_CASE_METHOD(Fixture, "A builder's field takes its kind from the member", "[components]")
{
    Registry.Register<Probe>("probe", "Probe")
        .Field("flag", "Flag", &Probe::Flag)
        .Field("count", "Count", &Probe::Count, { .Range = std::pair(0.0f, 9.0f) })
        .Field("amount", "Amount", &Probe::Amount)
        .Field("offset", "Offset", &Probe::Offset, { .Uniform = true })
        .Field("title", "Title", &Probe::Title, {}, { .Tooltip = "What it is called" })
        .Field("tint", "Tint", &Probe::Tint)
        .Field("kind", "Kind", &Probe::Kind)
        .Field("mesh", "Mesh", &Probe::Mesh, { .SpawnsFrom = true })
        .Field("materials", "Materials", &Probe::Materials, { .Element = { .DropTarget = true } });

    const ComponentType& probe = Type("probe");
    REQUIRE(probe.Fields.size() == 9);

    const Probe defaults;
    Probe changed;
    changed.Count = 9;
    changed.Tint = Color{ glm::vec3(0.1f) };

    SECTION("Each is written as its type is")
    {
        CHECK(Written(probe, "flag", &defaults) == true);
        CHECK(Written(probe, "count", &defaults) == 4);
        CHECK(Written(probe, "amount", &defaults) == 2.5);
        CHECK(Written(probe, "offset", &defaults) == nlohmann::ordered_json::array({ 1.0, 2.0, 3.0 }));
        CHECK(Written(probe, "title", &defaults) == "probe");
        CHECK(Written(probe, "tint", &defaults) == nlohmann::ordered_json::array({ 0.5, 0.5, 0.5 }));
        CHECK(Written(probe, "kind", &defaults) == "spot");
        CHECK(Written(probe, "materials", &defaults) == nlohmann::ordered_json::array());
    }

    SECTION("Every field compares by its member")
    {
        for (const FieldInfo& field : probe.Fields)
            CHECK(field.Equal);

        CHECK_FALSE(Field(probe, "count").Equal(&defaults, &changed));
        CHECK_FALSE(Field(probe, "tint").Equal(&defaults, &changed));
        CHECK(Field(probe, "title").Equal(&defaults, &changed));
    }

    SECTION("An asset field and a list of them can be dropped on, and others can't")
    {
        REQUIRE(Field(probe, "mesh").Drop);
        CHECK(Field(probe, "mesh").Drop->SpawnsFrom);
        CHECK_FALSE(Field(probe, "mesh").Drop->DropTarget);
        CHECK(Field(probe, "mesh").Drop->Type.Is<Mesh>());

        REQUIRE(Field(probe, "materials").Drop);
        CHECK_FALSE(Field(probe, "materials").Drop->SpawnsFrom);
        CHECK(Field(probe, "materials").Drop->DropTarget);
        CHECK(Field(probe, "materials").Drop->Type.Is<Material>());

        CHECK_FALSE(Field(probe, "amount").Drop);
        CHECK_FALSE(Field(probe, "kind").Drop);
    }

    SECTION("The options are the field's tooltip")
    {
        CHECK(Field(probe, "title").Tooltip == "What it is called");
        CHECK(Field(probe, "flag").Tooltip.empty());
    }

    SECTION("Dropping an asset sets the member")
    {
        probe.Add(Thing);

        const MeshID mesh = Assets.Database().Find<Mesh>("thing.obj");
        REQUIRE(Field(probe, "mesh").Drop->Assign(probe.Get(Thing), mesh, Assets));
        CHECK(static_cast<const Probe*>(probe.Get(Thing))->Mesh == mesh);

        // A list without entries has nowhere to put it
        CHECK_FALSE(Field(probe, "materials").Drop->Assign(probe.Get(Thing), Assets.Database().Find<Material>("thing.mat"), Assets));
    }
}

TEST_CASE_METHOD(Fixture, "Native types are found by their C++ type", "[components]")
{
    CHECK(Registry.Find<LightComponent>() == &Type("light"));
    CHECK(Registry.Find<MeshRendererComponent>() == &Type("meshRenderer"));
    CHECK_FALSE(Registry.Find<Probe>());

    const ComponentType* health = Registry.RegisterRuntime("health", "Health").Type();
    REQUIRE(health);
    CHECK(health->NativeType == 0);
    CHECK(Type("light").NativeType != 0);
}

TEST_CASE_METHOD(Fixture, "Each engine component names its icon", "[components]")
{
    const LightComponent directional{ .Type = LightType::Directional };
    const LightComponent point{ .Type = LightType::Point };
    const LightComponent spot{ .Type = LightType::Spot };
    const MeshRendererComponent renderer;
    const TransformComponent transform;

    CHECK(Type("transform").Icon(&transform) == "move-3d");
    CHECK(Type("meshRenderer").Icon(&renderer) == "box");
    CHECK(Type("light").Icon(&directional) == "sun");
    CHECK(Type("light").Icon(&point) == "lightbulb");
    CHECK(Type("light").Icon(&spot) == "cone");
}

TEST_CASE_METHOD(Fixture, "Presets set up a component", "[components]")
{
    const auto preset = [](const ComponentType& type, std::string_view name) -> const ComponentPreset&
    {
        const auto found = std::ranges::find(type.Presets, name, &ComponentPreset::Name);
        REQUIRE(found != type.Presets.end());
        return *found;
    };

    SECTION("A light's type")
    {
        const ComponentType& light = Type("light");
        CHECK(preset(light, "Directional").Menu == "Light");

        ApplyPreset(light, preset(light, "Directional"), Thing, Assets.Database());
        CHECK(Thing.GetComponent<LightComponent>().Type == LightType::Directional);
    }

    SECTION("A camera")
    {
        const ComponentType& camera = Type("camera");
        CHECK(preset(camera, "Camera").Menu == "Camera");

        ApplyPreset(camera, preset(camera, "Camera"), Thing, Assets.Database());
        CHECK(Thing.GetComponent<CameraComponent>() == CameraComponent{});
    }

    SECTION("A built-in mesh, which is loaded with what the entity refers to")
    {
        const ComponentType& renderer = Type("meshRenderer");
        CHECK(preset(renderer, "Cube").Menu == "3D Object");

        ApplyPreset(renderer, preset(renderer, "Cube"), Thing, Assets.Database());

        const auto& component = Thing.GetComponent<MeshRendererComponent>();
        CHECK(component.MeshAsset == Assets.Database().Find<Mesh>("engine/meshes/SM_Cube.obj"));

        LoadComponentAssets(Assets, Thing);
        CHECK(Assets.Find(component.MeshAsset));
    }
}

TEST_CASE_METHOD(Fixture, "A material list has one entry per slot of the mesh", "[components]")
{
    const ComponentType& renderer = Type("meshRenderer");
    const FieldInfo& materials = Field(renderer, "materials");

    renderer.Add(Thing);

    Recording recording{ .Assets = &Assets };
    const FieldWidgets widgets = recording.Widgets();

    SECTION("Without a mesh, one per held entry")
    {
        Thing.GetComponent<MeshRendererComponent>().MaterialAssets.resize(2);
        materials.Draw(renderer.Get(Thing), widgets);

        REQUIRE(recording.Labels.size() == 2);
        CHECK(recording.Labels[0] == "Material 0");
        CHECK(recording.Labels[1] == "Material 1");
        CHECK(recording.Empties[1] == AssetID(engine_materials::Default(Assets.Database())));
    }

    SECTION("With one, named after its slots")
    {
        Thing.GetComponent<MeshRendererComponent>().MeshAsset = Assets.Database().Find<Mesh>("two.obj");
        materials.Draw(renderer.Get(Thing), widgets);

        REQUIRE(recording.Labels.size() == 2);
        CHECK(recording.Labels[0] == "stone");
        CHECK(recording.Labels[1] == "wood");
        CHECK(recording.Empties[0] == AssetID(engine_materials::Default(Assets.Database())));
        CHECK(recording.Empties[1] == AssetID(engine_materials::Default(Assets.Database())));

        // Looking at the list doesn't size the component's own
        CHECK(Thing.GetComponent<MeshRendererComponent>().MaterialAssets.empty());
    }
}

TEST_CASE_METHOD(Fixture, "A component is written as it is", "[components]")
{
    const ComponentType& renderer = Type("meshRenderer");
    const MaterialID chosen = Assets.Database().Find<Material>("thing.mat");

    renderer.Add(Thing);
    auto& component = Thing.GetComponent<MeshRendererComponent>();
    component.MeshAsset = Assets.Database().Find<Mesh>("two.obj");

    // An empty entry stays empty, and the default, once chosen, stays chosen
    component.MaterialAssets = { chosen, MaterialID{} };
    nlohmann::ordered_json saved = Written(renderer, "materials", &component);
    REQUIRE(saved.size() == 2);
    CHECK(saved[0] == asset_references::Write(Assets.Database(), chosen));
    CHECK(saved[1].is_null());

    component.MaterialAssets = { engine_materials::Default(Assets.Database()) };
    saved = Written(renderer, "materials", &component);
    REQUIRE(saved.size() == 1);
    CHECK(saved[0] == asset_references::Write(Assets.Database(), engine_materials::Default(Assets.Database())));
}

TEST_CASE_METHOD(Fixture, "Dropped assets find their field", "[components]")
{
    const ComponentType& renderer = Type("meshRenderer");

    const FieldRef spawn = FindSpawnField(Registry, AssetType::Of<Mesh>());
    REQUIRE(spawn);
    CHECK(spawn.Type == &renderer);
    CHECK(renderer.Fields[spawn.Field].Key == "mesh");
    CHECK_FALSE(FindSpawnField(Registry, AssetType::Of<Material>()));
    CHECK_FALSE(FindSpawnField(Registry, AssetType::Of<Texture>()));

    SECTION("An entity takes what it has a field for")
    {
        CHECK_FALSE(FindDropField(Registry, Thing, AssetType::Of<Material>()));

        renderer.Add(Thing);

        const FieldRef drop = FindDropField(Registry, Thing, AssetType::Of<Material>());
        REQUIRE(drop);
        CHECK(drop.Type == &renderer);
        CHECK(renderer.Fields[drop.Field].Key == "materials");

        // The mesh makes entities, it isn't set on one
        CHECK_FALSE(FindDropField(Registry, Thing, AssetType::Of<Mesh>()));
    }

    SECTION("Assigning a mesh sets its companion materials, and pads the list to the slots")
    {
        renderer.Add(Thing);
        REQUIRE(AssignAsset(renderer, spawn.Field, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));

        const auto& component = Thing.GetComponent<MeshRendererComponent>();
        const MaterialID stone = Assets.Database().Find<Material>("materials/stone.mat");
        const MaterialID wood = Assets.Database().Find<Material>("materials/wood.mat");
        REQUIRE(stone);
        REQUIRE(wood);
        CHECK(component.MeshAsset == Assets.Database().Find<Mesh>("two.obj"));
        CHECK(component.MaterialAssets == std::vector{ stone, wood });

        // Dropping a material sets the first
        const FieldRef drop = FindDropField(Registry, Thing, AssetType::Of<Material>());
        const MaterialID material = Assets.Database().Find<Material>("thing.mat");
        REQUIRE(AssignAsset(*drop.Type, drop.Field, Thing, material, Assets));

        REQUIRE(component.MaterialAssets.size() == 2);
        CHECK(component.MaterialAssets[0] == material);
        CHECK(component.MaterialAssets[1] == wood);

        // Assigning the mesh again replaces what was picked
        REQUIRE(AssignAsset(renderer, spawn.Field, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));
        CHECK(component.MaterialAssets == std::vector{ stone, wood });
    }

    SECTION("What is assigned is loaded, with what it refers to")
    {
        AssetManager fresh(Temp.Path());
        const MeshID mesh = fresh.Database().Find<Mesh>("two.obj");
        const MaterialID stone = fresh.Database().Find<Material>("materials/stone.mat");
        REQUIRE(stone);

        World.Clear();
        const Entity entity = World.CreateEntity("Loaded");
        renderer.Add(entity);

        CHECK(AssignAsset(renderer, spawn.Field, entity, mesh, fresh));
        CHECK(fresh.Find(mesh));
        CHECK(fresh.Find(stone));
        CHECK(fresh.Find(fresh.Get(stone).Shader));
    }

    SECTION("A companion that was deleted leaves its slot empty")
    {
        const MaterialID stone = Assets.Database().Find<Material>("materials/stone.mat");
        const MaterialID wood = Assets.Database().Find<Material>("materials/wood.mat");
        REQUIRE(Assets.Delete(stone));

        renderer.Add(Thing);
        REQUIRE(AssignAsset(renderer, spawn.Field, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));

        CHECK(Thing.GetComponent<MeshRendererComponent>().MaterialAssets == std::vector{ MaterialID{}, wood });
    }

    SECTION("A mesh without companions sizes the list to its slot and leaves it empty")
    {
        renderer.Add(Thing);
        REQUIRE(AssignAsset(renderer, spawn.Field, Thing, Assets.Database().Find<Mesh>("thing.obj"), Assets));

        CHECK(Thing.GetComponent<MeshRendererComponent>().MaterialAssets == std::vector<MaterialID>(1));
    }

    SECTION("Clearing the mesh leaves the materials as they were")
    {
        renderer.Add(Thing);
        REQUIRE(AssignAsset(renderer, spawn.Field, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));
        const std::vector<MaterialID> before = Thing.GetComponent<MeshRendererComponent>().MaterialAssets;

        Thing.GetComponent<MeshRendererComponent>().MeshAsset = {};
        AssignField(renderer, spawn.Field, Thing, Assets);

        CHECK(Thing.GetComponent<MeshRendererComponent>().MaterialAssets == before);
    }

    SECTION("A list without slots has nowhere to put it")
    {
        renderer.Add(Thing);

        const FieldRef drop = FindDropField(Registry, Thing, AssetType::Of<Material>());
        CHECK_FALSE(AssignAsset(*drop.Type, drop.Field, Thing, Assets.Database().Find<Material>("thing.mat"), Assets));

        CHECK(Thing.GetComponent<MeshRendererComponent>().MaterialAssets.empty());
    }
}

TEST_CASE_METHOD(Fixture, "An id that clashes with a node key is refused", "[components]")
{
    const LogCounter errors(LogLevel::Error, "can't be a component's id");

    CHECK_FALSE(Registry.RegisterRuntime("position", "Position").Type());
    CHECK(errors.Count() == 1);

    CHECK_FALSE(Registry.RegisterRuntime("children", "Children").Type());
    CHECK(errors.Count() == 2);

    CHECK(Registry.IsNodeKey("scale"));
    CHECK_FALSE(Registry.IsNodeKey("light"));
}

TEST_CASE_METHOD(Fixture, "A camera's far clip stays beyond its near clip", "[components]")
{
    const ComponentType& camera = Type("camera");

    Thing.AddComponent<CameraComponent>(CameraComponent{ .NearClip = 20.0f, .FarClip = 5.0f });
    AssignField(camera, *camera.FindField("near"), Thing, Assets);

    const auto& written = Thing.GetComponent<CameraComponent>();
    CHECK(written.NearClip == 20.0f);
    CHECK(written.FarClip > written.NearClip);
}

TEST_CASE_METHOD(Fixture, "A camera shows the field of view or the size for its projection", "[components]")
{
    const ComponentType& camera = Type("camera");

    const CameraComponent perspective{ .Projection = CameraProjection::Perspective };
    const CameraComponent orthographic{ .Projection = CameraProjection::Orthographic };

    REQUIRE(Field(camera, "fov").Visible);
    REQUIRE(Field(camera, "orthographicSize").Visible);
    CHECK(Field(camera, "fov").Visible(&perspective));
    CHECK_FALSE(Field(camera, "fov").Visible(&orthographic));
    CHECK_FALSE(Field(camera, "orthographicSize").Visible(&perspective));
    CHECK(Field(camera, "orthographicSize").Visible(&orthographic));

    CHECK_FALSE(Field(camera, "projection").Visible);
    CHECK_FALSE(Field(camera, "near").Visible);
    CHECK_FALSE(Field(camera, "far").Visible);
}
