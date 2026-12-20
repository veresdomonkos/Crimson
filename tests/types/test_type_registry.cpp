#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/assets/asset_fields.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/types/type_builder.hpp>
#include <crimson/types/type_registry.hpp>

#include "support/asset_loading.hpp"
#include "support/log_counter.hpp"
#include "support/scene_write_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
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

    // What the hook of a field has run for
    int HookRuns = 0;

    void CountUpdate(int* count, entt::registry&, entt::entity)
    {
        ++*count;
    }

    struct Hooked
    {
        int32_t Count = 4;
        float Amount = 2.5f;
    };

    // A title and a toggle for the header slots, which are registered in the opposite order from the slots
    struct Caption
    {
        std::string Text;
    };

    struct Dimmed
    {
        bool operator==(const Dimmed&) const = default;
    };
}

namespace crimson
{
    template <>
    struct TypeDescription<Probe>
    {
        static constexpr std::string_view kId = "probe";
        static constexpr std::string_view kName = "Probe";

        static void Describe(TypeBuilder<Probe>& type)
        {
            type.Facet<ComponentBuilder<Probe>>()
                .Field("flag", "Flag", &Probe::Flag)
                .Field("count", "Count", &Probe::Count, { .Range = std::pair(0.0f, 9.0f) })
                .Field("amount", "Amount", &Probe::Amount)
                .Field("offset", "Offset", &Probe::Offset, { .Uniform = true })
                .Field("title", "Title", &Probe::Title, {}, { .Tooltip = "What it is called" })
                .Field("tint", "Tint", &Probe::Tint)
                .Field("kind", "Kind", &Probe::Kind)
                .Field("mesh", "Mesh", &Probe::Mesh, { .SpawnsFrom = true })
                .Field("materials", "Materials", &Probe::Materials, { .Element = { .DropTarget = true } });
        }
    };

    template <>
    struct TypeDescription<Caption>
    {
        static constexpr std::string_view kId = "caption";
        static constexpr std::string_view kName = "Caption";

        static void Describe(TypeBuilder<Caption>& type)
        {
            type.Facet<ComponentBuilder<Caption>>().InHeader(HeaderSlot::Title).Field("text", "Text", &Caption::Text);
        }
    };

    template <>
    struct TypeDescription<Dimmed>
    {
        static constexpr std::string_view kId = "dimmed";
        static constexpr std::string_view kName = "Dimmed";

        static void Describe(TypeBuilder<Dimmed>& type)
        {
            type.Facet<ComponentBuilder<Dimmed>>().InlineFlag("dimmed", true).InHeader(HeaderSlot::Toggle);
        }
    };

    template <>
    struct TypeDescription<Hooked>
    {
        static constexpr std::string_view kId = "hooked";
        static constexpr std::string_view kName = "Hooked";

        static void Describe(TypeBuilder<Hooked>& type)
        {
            type.Facet<ComponentBuilder<Hooked>>()
                .Field("count", "Count", &Hooked::Count)
                .Field("amount", "Amount", &Hooked::Amount)
                .WhenAssigned(&Hooked::Count, [](Hooked& hooked, const AssetManager&) { ++HookRuns; hooked.Amount = 9.0f; });
        }
    };
}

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
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        TypeRegistry& Registry = Runtime.Types();
        Scene World;
        Entity Thing = World.CreateEntity("Thing");

        Fixture() { LoadAll(Assets); }

        // A registry of the test's own, apart from any scene, as the facets work on any
        entt::registry Bare;

        const TypeInfo& Type(std::string_view id) const
        {
            const TypeInfo* type = Registry.Find(id);
            REQUIRE(type);
            return *type;
        }

        static const FieldInfo& Field(const TypeInfo& type, std::string_view key)
        {
            const FieldInfo* field = type.FindField(key);
            REQUIRE(field);
            return *field;
        }

        // The entity's component of the type, which is empty if it hasn't one
        [[nodiscard]] ConstAnyPtr Found(const TypeInfo& type, Entity entity) const
        {
            return entity.Find(type);
        }

        // Changes the entity's component through a pointer that lasts for the call
        void Patch(const TypeInfo& type, Entity entity, const std::function<void(MutAnyPtr)>& change) const
        {
            entity.Patch(type, change);
        }

        // What a field writes for a component
        [[nodiscard]] nlohmann::ordered_json Written(const TypeInfo& type, std::string_view key, ConstAnyPtr component) const
        {
            const DocumentContext context = Assets.Context();
            const std::optional<nlohmann::ordered_json> written = Field(type, key).Write(component, &context);
            REQUIRE(written);
            return *written;
        }

        // Reads a value into a component as a file would
        void Read(const TypeInfo& type, std::string_view key, const nlohmann::ordered_json& value, MutAnyPtr component) const
        {
            const DocumentContext context = Assets.Context();
            Field(type, key).Read(value, component, FieldReadContext{ &context, "test", key });
        }

        // The same, for a component an entity has
        void Read(const TypeInfo& type, std::string_view key, const nlohmann::ordered_json& value, Entity entity) const
        {
            Patch(type, entity, [&](MutAnyPtr component) { Read(type, key, value, component); });
        }

        // What a field of an entity's component writes
        [[nodiscard]] nlohmann::ordered_json Written(const TypeInfo& type, std::string_view key, Entity entity) const
        {
            return Written(type, key, Found(type, entity));
        }

        // The same three for an entity of Bare, through the type's facet
        [[nodiscard]] ConstAnyPtr Found(const TypeInfo& type, entt::entity entity) const { return ComponentOf(type)->Find(Bare, entity); }

        void Read(const TypeInfo& type, std::string_view key, const nlohmann::ordered_json& value, entt::entity entity)
        {
            ComponentOf(type)->Patch(Bare, entity, [&](MutAnyPtr component) { Read(type, key, value, component); });
        }

        [[nodiscard]] nlohmann::ordered_json Written(const TypeInfo& type, std::string_view key, entt::entity entity) const
        {
            return Written(type, key, Found(type, entity));
        }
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
            widgets.Context = Assets;

            widgets.Extensions.Add<AssetFieldWidgets>().Asset = [this](std::string_view label, AssetID&, const TypeInfo&, AssetID empty, AssetID, bool)
            {
                Labels.emplace_back(label);
                Empties.push_back(empty);
                return false;
            };

            widgets.List = [](std::string_view, size_t, const std::function<bool()>& entries) { return entries(); };
            widgets.Entry = [](size_t, const std::function<bool()>& draw) { return draw(); };
            return widgets;
        }
    };
}

TEST_CASE_METHOD(Fixture, "The engine's components are registered in the order they are saved in", "[components]")
{
    std::vector<std::string> ids;
    for (const TypeInfo& type : Components(Registry))
        ids.push_back(type.Id);

    REQUIRE(ids.size() >= 6);
    CHECK(ids[0] == "entityName");
    CHECK(ids[1] == "entityInactive");
    CHECK(ids[2] == "transform");
    CHECK(ids[3] == "light");
    CHECK(ids[4] == "camera");
    CHECK(ids[5] == "meshRenderer");

    CHECK(Type("transform").InlineInFile);
    CHECK_FALSE(ComponentOf(Type("transform"))->Addable);
    CHECK(ComponentOf(Type("light"))->Addable);
    CHECK_FALSE(Registry.Find("nothing"));
}

TEST_CASE_METHOD(Fixture, "The name and the inactive tag are inline components that the editor draws in the header", "[components]")
{
    const TypeInfo& name = Type("entityName");
    const TypeInfo& inactive = Type("entityInactive");

    CHECK(name.InlineInFile);
    CHECK_FALSE(ComponentOf(name)->Addable);
    CHECK(ComponentOf(name)->Header == HeaderSlot::Title);

    REQUIRE(inactive.Flag);
    CHECK(inactive.InlineInFile);
    CHECK(inactive.Flag->Key == "active");
    CHECK_FALSE(inactive.Flag->WhenPresent);
    CHECK_FALSE(ComponentOf(inactive)->Addable);
    CHECK(ComponentOf(inactive)->Header == HeaderSlot::Toggle);

    CHECK(ComponentOf(Type("transform"))->Header == HeaderSlot::None);
    CHECK(HeaderType(Registry, HeaderSlot::Title) == &name);
    CHECK(HeaderType(Registry, HeaderSlot::Toggle) == &inactive);

    // Their keys are the node's, whatever the ids of their types are
    CHECK(Registry.IsNodeKey("name"));
    CHECK(Registry.IsNodeKey("active"));
    CHECK_FALSE(Registry.IsNodeKey("entityName"));
}

TEST_CASE("Each slot of the header has its own type, whatever order the types were registered in", "[components]")
{
    TypeRegistry types;

    // The title first, though its slot is after the toggle's
    REQUIRE(types.Register<Caption>());
    CHECK(HeaderType(types, HeaderSlot::Title));
    CHECK_FALSE(HeaderType(types, HeaderSlot::Toggle));

    REQUIRE(types.Register<Dimmed>());
    CHECK(HeaderType(types, HeaderSlot::Title) == types.Find("caption"));
    CHECK(HeaderType(types, HeaderSlot::Toggle) == types.Find("dimmed"));
}

TEST_CASE_METHOD(Fixture, "A tag is a component without a value, that its facet finds, copies and compares", "[components]")
{
    const TypeInfo& inactive = Type("entityInactive");
    const ComponentFacet& facet = *ComponentOf(inactive);
    const entt::entity first = Bare.create();
    const entt::entity second = Bare.create();

    CHECK_FALSE(Found(inactive, first));
    CHECK(facet.Equal(Bare, first, Bare, second));

    facet.Add(Bare, first);
    CHECK(Found(inactive, first));
    CHECK(Found(inactive, first).Type() == &inactive);

    // One has it and the other doesn't
    CHECK_FALSE(facet.Equal(Bare, first, Bare, second));

    facet.Copy(Bare, first, Bare, second);
    CHECK(facet.Has(Bare, second));
    CHECK(facet.Equal(Bare, first, Bare, second));

    // Copied as a value too, which an edit's before and after are
    const AnyValue value = inactive.Value->Copy(Found(inactive, first));
    REQUIRE(value);
    CHECK(inactive.Value->Equal(value.View(), Found(inactive, second)));

    SECTION("Patching a present tag announces it once and leaves it there")
    {
        int updates = 0;
        Bare.on_update<InactiveComponent>().connect<&CountUpdate>(&updates);

        facet.Patch(Bare, first, [](MutAnyPtr) {});
        CHECK(updates == 1);
        CHECK(facet.Has(Bare, first));
    }
}

TEST_CASE_METHOD(Fixture, "A native component's fields go through its members", "[components]")
{
    const TypeInfo& light = Type("light");

    SECTION("They are written as the member says")
    {
        const LightComponent component{ .Type = LightType::Spot, .Intensity = 4.0f };

        CHECK(Written(light, "type", ConstAnyPtr(&component)) == "spot");
        CHECK(Written(light, "intensity", ConstAnyPtr(&component)) == 4.0);
        CHECK(Written(light, "color", ConstAnyPtr(&component)) == nlohmann::ordered_json::array({ 1.0, 1.0, 1.0 }));
    }

    SECTION("Reading them changes the component")
    {
        LightComponent component;

        Read(light, "intensity", 7.0, MutAnyPtr(&component));
        Read(light, "type", "directional", MutAnyPtr(&component));
        Read(light, "color", nlohmann::ordered_json::array({ 0.5, 0.25, 1.0 }), MutAnyPtr(&component));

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
        Read(light, "type", "laser", MutAnyPtr(&component));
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
        Thing.Emplace<LightComponent>(LightComponent{ .InnerConeDegrees = 50.0f, .OuterConeDegrees = 30.0f });

        AssignField(Field(light, "innerCone"), Thing, Assets);

        CHECK(Thing.Get<LightComponent>().InnerConeDegrees == 30.0f);
    }
}

TEST_CASE_METHOD(Fixture, "Asset fields keep their asset's type", "[components]")
{
    const TypeInfo& renderer = Type("meshRenderer");
    const MeshID mesh = Assets.Database().Find<Mesh>("thing.obj");
    const MaterialID material = Assets.Database().Find<Material>("thing.mat");
    REQUIRE(mesh);
    REQUIRE(material);

    REQUIRE(DropOf(Field(renderer, "mesh")));
    REQUIRE(DropOf(Field(renderer, "materials")));
    CHECK(DropOf(Field(renderer, "mesh"))->Type == &TypeOf<Mesh>());
    CHECK(DropOf(Field(renderer, "materials"))->Type == &TypeOf<Material>());

    MeshRendererComponent component;

    Read(renderer, "mesh", asset_references::Write(Assets.Database(), mesh), MutAnyPtr(&component));
    Read(renderer, "materials", nlohmann::ordered_json::array({ asset_references::Write(Assets.Database(), material), asset_references::Write(Assets.Database(), mesh) }), MutAnyPtr(&component));

    CHECK(component.MeshAsset == mesh);

    // A mesh isn't a material, so that slot is left empty
    REQUIRE(component.MaterialAssets.size() == 2);
    CHECK(component.MaterialAssets[0] == material);
    CHECK_FALSE(component.MaterialAssets[1]);
}

TEST_CASE_METHOD(Fixture, "A component is added, found and removed through its type", "[components]")
{
    const TypeInfo& light = Type("light");
    const ComponentFacet& facet = *ComponentOf(light);

    const entt::entity entity = Bare.create();

    CHECK_FALSE(facet.Has(Bare, entity));
    CHECK_FALSE(Found(light, entity));

    facet.Add(Bare, entity);
    CHECK(facet.Has(Bare, entity));
    CHECK(Found(light, entity).TryAs<LightComponent>() == Bare.try_get<LightComponent>(entity));
    CHECK(Found(light, entity).Type() == &light);

    facet.Remove(Bare, entity);
    CHECK_FALSE(Bare.all_of<LightComponent>(entity));
    CHECK_FALSE(Found(light, entity));
}

TEST_CASE_METHOD(Fixture, "Patching a component announces it every time, through its facet and through the entity", "[components]")
{
    const TypeInfo& light = Type("light");
    const ComponentFacet& facet = *ComponentOf(light);

    SECTION("Its facet announces it to the registry")
    {
        const entt::entity entity = Bare.create();
        facet.Add(Bare, entity);

        int updates = 0;
        Bare.on_update<LightComponent>().connect<&CountUpdate>(&updates);

        facet.Patch(Bare, entity, [](MutAnyPtr component) { component.As<LightComponent>().Intensity = 8.0f; });
        CHECK(updates == 1);
        CHECK(Bare.get<LightComponent>(entity).Intensity == 8.0f);
    }

    SECTION("The entity tells the scene's observer, by the type and by the C++ type")
    {
        Thing.Emplace<LightComponent>();
        const crimson::tests::SceneWriteCounter counter(World);

        Thing.Patch(light, [](MutAnyPtr component) { component.As<LightComponent>().Intensity = 9.0f; });
        CHECK(counter.Writes(light) == 1);

        Thing.Patch<LightComponent>([](LightComponent& component) { component.Intensity = 10.0f; });
        CHECK(counter.Writes(light) == 2);
        CHECK(Thing.Get<LightComponent>().Intensity == 10.0f);
    }
}

TEST_CASE_METHOD(Fixture, "A component can be registered from data, with no C++ type", "[components]")
{
    RuntimeComponentBuilder builder = RegisterRuntimeComponent(Registry, "health", "Health");
    builder.Field("max", "Max", int32_t{ 3 })
           .Field("regen", "Regen", 0.5f)
           .Field("tag", "Tag", std::string("none"))
           .Field("tint", "Tint", Color{ glm::vec3(0.25f) })
           .Field("owner", "Owner", EntityID{});

    const TypeInfo* health = builder.Type();
    REQUIRE(health);
    CHECK(Registry.Find("health") == health);
    REQUIRE(health->Fields.size() == 5);

    const ComponentFacet& facet = *ComponentOf(*health);

    SECTION("It is added with its initial values, edited and removed")
    {
        const entt::entity entity = Bare.create();

        CHECK_FALSE(facet.Has(Bare, entity));
        facet.Add(Bare, entity);
        REQUIRE(facet.Has(Bare, entity));

        // Pointers to it are of its own type, and not of the C++ one that holds the values
        CHECK(Found(*health, entity).Type() == health);

        CHECK(Written(*health, "max", entity) == 3);
        CHECK(Written(*health, "regen", entity) == 0.5);
        CHECK(Written(*health, "tag", entity) == "none");

        Read(*health, "max", 10, entity);
        Read(*health, "tag", "boss", entity);

        CHECK(Written(*health, "max", entity) == 10);
        CHECK(Written(*health, "tag", entity) == "boss");

        facet.Remove(Bare, entity);
        CHECK_FALSE(facet.Has(Bare, entity));
    }

    SECTION("Each entity has its own values, which go with it")
    {
        const entt::entity first = Bare.create();
        const entt::entity second = Bare.create();
        facet.Add(Bare, first);
        facet.Add(Bare, second);

        Read(*health, "max", 7, second);
        CHECK(Written(*health, "max", first) == 3);
        CHECK(Written(*health, "max", second) == 7);

        Bare.destroy(second);
        CHECK(facet.Has(Bare, first));
    }

    SECTION("It has value hooks of its own type")
    {
        const entt::entity entity = Bare.create();
        facet.Add(Bare, entity);
        Read(*health, "max", 12, entity);

        const ValueHooks& hooks = *health->Value;

        // Made with its fields' initial values, and of its own type, not the C++ one that holds them
        AnyValue made = hooks.Construct();
        REQUIRE(made);
        CHECK(made.Type() == health);

        AnyValue copy = hooks.Copy(Found(*health, entity));
        REQUIRE(copy);
        CHECK(copy.Type() == health);
        CHECK_FALSE(hooks.Equal(made.View(), copy.View()));

        // Assigned back, they are the same, and a changed field is seen
        copy.Patch([&](MutAnyPtr target) { hooks.Assign(target, made.View()); });
        CHECK(hooks.Equal(made.View(), copy.View()));

        copy.Patch([&](MutAnyPtr target) { Field(*health, "tag").Read("changed", target, FieldReadContext{}); });
        CHECK_FALSE(hooks.Equal(made.View(), copy.View()));
    }

    SECTION("The scene's writes find, add, patch, copy and remove it by its type")
    {
        const Entity other = World.CreateEntity("Other");
        Thing.Emplace(*health);
        other.Emplace(*health);

        Read(*health, "max", 5, Thing);
        World.Entities().CopyComponent(*health, World.Entities(), Thing.GetRaw(), other.GetRaw());
        CHECK(Written(*health, "max", other) == 5);

        // Nothing is copied from an entity that hasn't it, and it is removed by its type too
        other.Remove(*health);
        World.Entities().CopyComponent(*health, World.Entities(), other.GetRaw(), Thing.GetRaw());
        CHECK_FALSE(other.Has(*health));
        CHECK_FALSE(other.Find(*health));
        CHECK(Written(*health, "max", Thing) == 5);
    }

    SECTION("Its facet compares by the same hooks")
    {
        const entt::entity first = Bare.create();
        const entt::entity second = Bare.create();
        facet.Add(Bare, first);
        facet.Add(Bare, second);

        CHECK(facet.Equal(Bare, first, Bare, second));

        Read(*health, "max", 5, second);
        CHECK_FALSE(facet.Equal(Bare, first, Bare, second));
    }

    SECTION("It is copied and compared like any other")
    {
        const Entity other = World.CreateEntity("Other");
        Thing.Emplace(*health);
        Read(*health, "max", 12, Thing);

        CopyComponent(*health, Thing, other);
        REQUIRE(other.Has(*health));
        CHECK(Written(*health, "max", other) == 12);
        CHECK(health->Value->Equal(Found(*health, Thing), Found(*health, other)));

        // Copying over one that is there replaces it
        Read(*health, "max", 1, other);
        CHECK_FALSE(health->Value->Equal(Found(*health, Thing), Found(*health, other)));
        CopyComponent(*health, Thing, other);
        CHECK(Written(*health, "max", other) == 12);
    }

    SECTION("Its id can't be taken twice")
    {
        const LogCounter errors(LogLevel::Error, "health");

        RuntimeComponentBuilder another = RegisterRuntimeComponent(Registry, "health", "Another");
        CHECK_FALSE(another.Type());
        CHECK(errors.Count() == 1);

        // Fields given to it go nowhere
        another.Field("max", "Max", int32_t{ 1 });
        CHECK(Registry.Find("health")->Name == "Health");
        CHECK(Registry.Find("health")->Fields.size() == 5);
    }

    SECTION("Taking it back and registering it again gives the same type, with what is described again")
    {
        Thing.Emplace(*health);
        REQUIRE(Registry.Retire(*health));
        CHECK_FALSE(Registry.Find("health"));

        // What still points to it is valid, and is not found by what looks components up
        CHECK(health->Id == "health");
        CHECK(std::ranges::none_of(Components(Registry), [&](const TypeInfo& type) { return &type == health; }));

        const TypeInfo* again = RegisterRuntimeComponent(Registry, "health", "Health").Field("max", "Max", int32_t{ 5 }).Type();
        CHECK(again == health);
        CHECK(Registry.Find("health") == health);
        CHECK(health->Fields.size() == 1);

        // The components its entities have are still there, under the same pool
        CHECK(Thing.Has(*health));
    }
}

TEST_CASE_METHOD(Fixture, "A field's hook runs when the editor assigns it, and not when it is only read", "[components]")
{
    HookRuns = 0;

    const TypeInfo* hooked = Registry.Register<Hooked>();
    REQUIRE(hooked);
    Thing.Emplace(*hooked);

    SECTION("Reading a file doesn't run it")
    {
        Read(*hooked, "count", 6, Thing);
        CHECK(HookRuns == 0);
    }

    SECTION("Assigning does, and the hook sets other fields too")
    {
        Read(*hooked, "count", 9, Thing);
        AssignField(Field(*hooked, "count"), Thing, Assets);

        CHECK(HookRuns == 1);
        CHECK(Found(*hooked, Thing).As<Hooked>().Amount == 9.0f);
    }

    SECTION("A field with no hook is only constrained")
    {
        AssignField(Field(*hooked, "amount"), Thing, Assets);
        CHECK(HookRuns == 0);
    }
}

TEST_CASE_METHOD(Fixture, "A component is copied from one entity to another", "[components]")
{
    const Entity other = World.CreateEntity("Other");
    Thing.Emplace<LightComponent>(LightComponent{ .Color = Color{ glm::vec3(1.0f, 0.0f, 0.0f) }, .Intensity = 2.5f });

    const TypeInfo& light = Type("light");
    CopyComponent(light, Thing, other);

    REQUIRE(other.Has<LightComponent>());
    CHECK(other.Get<LightComponent>() == Thing.Get<LightComponent>());
    CHECK(light.Value->Equal(Found(light, Thing), Found(light, other)));

    other.Patch<LightComponent>([&](LightComponent& c) { c.Intensity = 1.0f; });
    CHECK_FALSE(light.Value->Equal(Found(light, Thing), Found(light, other)));

    SECTION("The name is copied, and the id of the entity it goes to stays")
    {
        const auto otherId = other.Get<IdComponent>().Id;

        CopyComponent(Type("entityName"), Thing, other);

        CHECK(other.Get<NameComponent>().Name == "Thing");
        CHECK(other.Get<IdComponent>().Id == otherId);
        CHECK(otherId != Thing.Get<IdComponent>().Id);
    }

    SECTION("Not when the first one doesn't have it")
    {
        CopyComponent(Type("meshRenderer"), Thing, other);
        CHECK_FALSE(other.Has<MeshRendererComponent>());
        CHECK_FALSE(Thing.Has<MeshRendererComponent>());
    }
}

TEST_CASE_METHOD(Fixture, "A builder's field takes its kind from the member", "[components]")
{
    const TypeInfo* registered = Registry.Register<Probe>();
    REQUIRE(registered);

    const TypeInfo& probe = *registered;
    REQUIRE(probe.Fields.size() == 9);

    const Probe defaults;
    Probe changed;
    changed.Count = 9;
    changed.Tint = Color{ glm::vec3(0.1f) };

    SECTION("Each is written as its type is")
    {
        CHECK(Written(probe, "flag", ConstAnyPtr(&defaults)) == true);
        CHECK(Written(probe, "count", ConstAnyPtr(&defaults)) == 4);
        CHECK(Written(probe, "amount", ConstAnyPtr(&defaults)) == 2.5);
        CHECK(Written(probe, "offset", ConstAnyPtr(&defaults)) == nlohmann::ordered_json::array({ 1.0, 2.0, 3.0 }));
        CHECK(Written(probe, "title", ConstAnyPtr(&defaults)) == "probe");
        CHECK(Written(probe, "tint", ConstAnyPtr(&defaults)) == nlohmann::ordered_json::array({ 0.5, 0.5, 0.5 }));
        CHECK(Written(probe, "kind", ConstAnyPtr(&defaults)) == "spot");
        CHECK(Written(probe, "materials", ConstAnyPtr(&defaults)) == nlohmann::ordered_json::array());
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
        const AssetDrop* mesh = DropOf(Field(probe, "mesh"));
        REQUIRE(mesh);
        CHECK(mesh->SpawnsFrom);
        CHECK_FALSE(mesh->DropTarget);
        CHECK(mesh->Type == &TypeOf<Mesh>());

        const AssetDrop* materials = DropOf(Field(probe, "materials"));
        REQUIRE(materials);
        CHECK_FALSE(materials->SpawnsFrom);
        CHECK(materials->DropTarget);
        CHECK(materials->Type == &TypeOf<Material>());

        CHECK_FALSE(DropOf(Field(probe, "amount")));
        CHECK_FALSE(DropOf(Field(probe, "kind")));
    }

    SECTION("The options are the field's tooltip")
    {
        CHECK(Field(probe, "title").Tooltip == "What it is called");
        CHECK(Field(probe, "flag").Tooltip.empty());
    }

    SECTION("Dropping an asset sets the member")
    {
        Thing.Emplace(probe);

        const MeshID mesh = Assets.Database().Find<Mesh>("thing.obj");
        Patch(probe, Thing, [&](MutAnyPtr component)
        {
            REQUIRE(DropOf(Field(probe, "mesh"))->Assign(component, mesh, Assets));

            // A list without entries has nowhere to put it
            CHECK_FALSE(DropOf(Field(probe, "materials"))->Assign(component, Assets.Database().Find<Material>("thing.mat"), Assets));
        });

        CHECK(Found(probe, Thing).As<Probe>().Mesh == mesh);
    }
}

TEST_CASE_METHOD(Fixture, "A native type is the same TypeInfo as its C++ type's", "[components]")
{
    CHECK(&TypeOf<LightComponent>() == &Type("light"));
    CHECK(&TypeOf<MeshRendererComponent>() == &Type("meshRenderer"));

    // Described, though not registered here
    CHECK_FALSE(Registry.Contains(TypeOf<Probe>()));

    const TypeInfo* health = RegisterRuntimeComponent(Registry, "health", "Health").Type();
    REQUIRE(health);

    // A type of data only is made by the registry that has it, and is none of the C++ types
    CHECK(Registry.Contains(*health));
    CHECK(health != &Type("light"));
    CHECK(health != &TypeOf<LightComponent>());
}

TEST_CASE_METHOD(Fixture, "Presets set up a component", "[components]")
{
    const auto preset = [](const TypeInfo& type, std::string_view name) -> const ComponentPreset&
    {
        const auto found = std::ranges::find(ComponentOf(type)->Presets, name, &ComponentPreset::Name);
        REQUIRE(found != ComponentOf(type)->Presets.end());
        return *found;
    };

    SECTION("A light's type")
    {
        const TypeInfo& light = Type("light");
        CHECK(preset(light, "Directional").Menu == "Light");

        ApplyPreset(light, preset(light, "Directional"), Thing, Assets.Database());
        CHECK(Thing.Get<LightComponent>().Type == LightType::Directional);
    }

    SECTION("A camera")
    {
        const TypeInfo& camera = Type("camera");
        CHECK(preset(camera, "Camera").Menu == "Camera");

        ApplyPreset(camera, preset(camera, "Camera"), Thing, Assets.Database());
        CHECK(Thing.Get<CameraComponent>() == CameraComponent{});
    }

    SECTION("A built-in mesh, which is loaded with what the entity refers to")
    {
        const TypeInfo& renderer = Type("meshRenderer");
        CHECK(preset(renderer, "Cube").Menu == "3D Object");

        ApplyPreset(renderer, preset(renderer, "Cube"), Thing, Assets.Database());

        const auto& component = Thing.Get<MeshRendererComponent>();
        CHECK(component.MeshAsset == Assets.Database().Find<Mesh>("engine/meshes/SM_Cube.obj"));

        LoadComponentAssets(Assets, Thing);
        CHECK(Assets.Find(component.MeshAsset));
    }
}

TEST_CASE_METHOD(Fixture, "A material list has one entry per slot of the mesh", "[components]")
{
    const TypeInfo& renderer = Type("meshRenderer");
    const FieldInfo& materials = Field(renderer, "materials");

    Thing.Emplace(renderer);

    Recording recording{ .Assets = &Assets };
    const FieldWidgets widgets = recording.Widgets();

    SECTION("Without a mesh, one per held entry")
    {
        Thing.Patch<MeshRendererComponent>([](MeshRendererComponent& component) { component.MaterialAssets.resize(2); });
        Patch(renderer, Thing, [&](MutAnyPtr component) { materials.Draw(component, widgets); });

        REQUIRE(recording.Labels.size() == 2);
        CHECK(recording.Labels[0] == "Material 0");
        CHECK(recording.Labels[1] == "Material 1");
        CHECK(recording.Empties[1] == AssetID(engine_materials::Default(Assets.Database())));
    }

    SECTION("With one, named after its slots")
    {
        Thing.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MeshAsset = Assets.Database().Find<Mesh>("two.obj"); });
        Patch(renderer, Thing, [&](MutAnyPtr component) { materials.Draw(component, widgets); });

        REQUIRE(recording.Labels.size() == 2);
        CHECK(recording.Labels[0] == "stone");
        CHECK(recording.Labels[1] == "wood");
        CHECK(recording.Empties[0] == AssetID(engine_materials::Default(Assets.Database())));
        CHECK(recording.Empties[1] == AssetID(engine_materials::Default(Assets.Database())));

        // Looking at the list doesn't size the component's own
        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets.empty());
    }
}

TEST_CASE_METHOD(Fixture, "A component is written as it is", "[components]")
{
    const TypeInfo& renderer = Type("meshRenderer");
    const MaterialID chosen = Assets.Database().Find<Material>("thing.mat");

    MeshRendererComponent component;
    component.MeshAsset = Assets.Database().Find<Mesh>("two.obj");

    // An empty entry stays empty, and the default, once chosen, stays chosen
    component.MaterialAssets = { chosen, MaterialID{} };
    nlohmann::ordered_json saved = Written(renderer, "materials", ConstAnyPtr(&component));
    REQUIRE(saved.size() == 2);
    CHECK(saved[0] == asset_references::Write(Assets.Database(), chosen));
    CHECK(saved[1].is_null());

    component.MaterialAssets = { engine_materials::Default(Assets.Database()) };
    saved = Written(renderer, "materials", ConstAnyPtr(&component));
    REQUIRE(saved.size() == 1);
    CHECK(saved[0] == asset_references::Write(Assets.Database(), engine_materials::Default(Assets.Database())));
}

TEST_CASE_METHOD(Fixture, "Dropped assets find their field", "[components]")
{
    const TypeInfo& renderer = Type("meshRenderer");

    const FieldInfo* spawnField = FindSpawnField(Registry, TypeOf<Mesh>());
    REQUIRE(spawnField);
    const FieldInfo& spawn = *spawnField;
    CHECK(spawn.Owner == &renderer);
    CHECK(spawn.Key == "mesh");
    CHECK_FALSE(FindSpawnField(Registry, TypeOf<Material>()));
    CHECK_FALSE(FindSpawnField(Registry, TypeOf<Texture>()));

    SECTION("An entity takes what it has a field for")
    {
        CHECK_FALSE(FindDropField(Registry, Thing, TypeOf<Material>()));

        Thing.Emplace(renderer);

        const FieldInfo* drop = FindDropField(Registry, Thing, TypeOf<Material>());
        REQUIRE(drop);
        CHECK(drop->Owner == &renderer);
        CHECK(drop->Key == "materials");

        // The mesh makes entities, it isn't set on one
        CHECK_FALSE(FindDropField(Registry, Thing, TypeOf<Mesh>()));
    }

    SECTION("Assigning a mesh sets the materials its import made, and pads the list to the slots")
    {
        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));

        const auto& component = Thing.Get<MeshRendererComponent>();
        const MeshID twoMesh = Assets.Database().Find<Mesh>("two.obj");
        const MaterialID stone = Assets.Database().As<Material>(Assets.Database().Output(twoMesh, "stone"));
        const MaterialID wood = Assets.Database().As<Material>(Assets.Database().Output(twoMesh, "wood"));
        REQUIRE(stone);
        REQUIRE(wood);
        CHECK(component.MeshAsset == Assets.Database().Find<Mesh>("two.obj"));
        CHECK(component.MaterialAssets == std::vector{ stone, wood });

        // Dropping a material sets the first
        const FieldInfo* drop = FindDropField(Registry, Thing, TypeOf<Material>());
        const MaterialID material = Assets.Database().Find<Material>("thing.mat");
        REQUIRE(drop);
        REQUIRE(AssignAsset(*drop, Thing, material, Assets));

        REQUIRE(component.MaterialAssets.size() == 2);
        CHECK(component.MaterialAssets[0] == material);
        CHECK(component.MaterialAssets[1] == wood);

        // Assigning the mesh again replaces what was picked
        REQUIRE(AssignAsset(spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));
        CHECK(component.MaterialAssets == std::vector{ stone, wood });
    }

    SECTION("What is assigned is loaded, with what it refers to")
    {
        ProjectRuntime freshRuntime(GetEngineResources(), Temp.Path());
        AssetManager& fresh = freshRuntime.Assets();
        const MeshID mesh = fresh.Database().Find<Mesh>("two.obj");
        const MaterialID stone = fresh.Database().As<Material>(fresh.Database().Output(mesh, "stone"));
        REQUIRE(stone);

        World.Clear();
        const Entity entity = World.CreateEntity("Loaded");
        entity.Emplace(renderer);

        CHECK(AssignAsset(spawn, entity, mesh, fresh));
        CHECK(fresh.Find(mesh));
        CHECK(fresh.Find(stone));
        CHECK(fresh.Find(fresh.Get(stone).Shader));
    }

    SECTION("A material that was extracted and then deleted leaves its slot empty")
    {
        const MeshID twoMesh = Assets.Database().Find<Mesh>("two.obj");
        const MaterialID stone = Assets.Database().As<Material>(Assets.Database().Output(twoMesh, "stone"));
        const MaterialID wood = Assets.Database().As<Material>(Assets.Database().Output(twoMesh, "wood"));
        const AssetID extracted = Assets.Extract(stone, "stone.mat");
        REQUIRE(extracted);
        REQUIRE(Assets.Delete(extracted));

        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == std::vector{ MaterialID{}, wood });
    }

    SECTION("A mesh without materials of its own sizes the list to its slot and leaves it empty")
    {
        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(spawn, Thing, Assets.Database().Find<Mesh>("thing.obj"), Assets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == std::vector<MaterialID>(1));
    }

    SECTION("Clearing the mesh leaves the materials as they were")
    {
        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));
        const std::vector<MaterialID> before = Thing.Get<MeshRendererComponent>().MaterialAssets;

        Thing.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MeshAsset = {}; });
        AssignField(spawn, Thing, Assets);

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == before);
    }

    SECTION("A drop is one write, and what the field already holds or a refused drop is none")
    {
        Thing.Emplace(renderer);
        const MeshID two = Assets.Database().Find<Mesh>("two.obj");

        {
            const crimson::tests::SceneWriteCounter counter(World);

            // The mesh, the materials its import made and the hooks that set them are one patch
            REQUIRE(AssignAsset(spawn, Thing, two, Assets));
            CHECK(counter.Writes(renderer) == 1);

            // The same mesh again sets what it already holds
            CHECK_FALSE(AssignAsset(spawn, Thing, two, Assets));
            CHECK(counter.Writes(renderer) == 1);
        }

        // A list that has no slots refuses a material
        Thing.Patch<MeshRendererComponent>([](MeshRendererComponent& component) { component.MeshAsset = {}; component.MaterialAssets.clear(); });
        const crimson::tests::SceneWriteCounter counter(World);

        const FieldInfo* drop = FindDropField(Registry, Thing, TypeOf<Material>());
        REQUIRE(drop);
        CHECK_FALSE(AssignAsset(*drop, Thing, Assets.Database().Find<Material>("thing.mat"), Assets));
        CHECK(counter.Writes() == 0);
    }

    SECTION("A list without slots has nowhere to put it")
    {
        Thing.Emplace(renderer);

        const FieldInfo* drop = FindDropField(Registry, Thing, TypeOf<Material>());
        REQUIRE(drop);
        CHECK_FALSE(AssignAsset(*drop, Thing, Assets.Database().Find<Material>("thing.mat"), Assets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets.empty());
    }
}

TEST_CASE_METHOD(Fixture, "An id that clashes with a node key is refused", "[components]")
{
    const LogCounter errors(LogLevel::Error, "can't be a type's id");

    CHECK_FALSE(RegisterRuntimeComponent(Registry, "position", "Position").Type());
    CHECK(errors.Count() == 1);

    CHECK_FALSE(RegisterRuntimeComponent(Registry, "children", "Children").Type());
    CHECK(errors.Count() == 2);

    CHECK(Registry.IsNodeKey("scale"));
    CHECK_FALSE(Registry.IsNodeKey("light"));
}

TEST_CASE_METHOD(Fixture, "A camera's far clip stays beyond its near clip", "[components]")
{
    const TypeInfo& camera = Type("camera");

    Thing.Emplace<CameraComponent>(CameraComponent{ .NearClip = 20.0f, .FarClip = 5.0f });
    AssignField(Field(camera, "near"), Thing, Assets);

    const auto& written = Thing.Get<CameraComponent>();
    CHECK(written.NearClip == 20.0f);
    CHECK(written.FarClip > written.NearClip);
}

TEST_CASE_METHOD(Fixture, "AssignField on a component's own value constrains it where it is", "[components]")
{
    const TypeInfo& camera = Type("camera");

    // Not an entity's: the editor draws on a copy and runs the hooks on that
    CameraComponent value{ .NearClip = 20.0f, .FarClip = 5.0f };
    AssignField(Field(camera, "near"), MutAnyPtr(&value), Assets);

    CHECK(value.NearClip == 20.0f);
    CHECK(value.FarClip > value.NearClip);
}

TEST_CASE_METHOD(Fixture, "A camera shows the field of view or the size for its projection", "[components]")
{
    const TypeInfo& camera = Type("camera");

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
