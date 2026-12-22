#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/types/type_builder.hpp>
#include <crimson/types/type_registry.hpp>

#include "crimson/editor/component_edits.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"

#include "support/asset_loading.hpp"
#include "support/gltf_files.hpp"
#include "support/scene_write_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using namespace crimson::editor;
using namespace crimson::tests::gltf;
using crimson::tests::LoadAll;
using crimson::tests::TempFolder;

namespace
{
    struct Hooked
    {
        int32_t Count = 4;
        float Amount = 2.5f;
    };

    // A mesh, and a list of materials that nothing gives slots
    struct Holder
    {
        MeshID Mesh;
        std::vector<MaterialID> Materials;
    };
}

namespace crimson
{
    template <>
    struct TypeDescription<Hooked>
    {
        static constexpr std::string_view kId = "test.hooked";
        static constexpr std::string_view kName = "Hooked";

        static void Describe(TypeBuilder<Hooked>& type)
        {
            type.Facet<ComponentBuilder<Hooked>>()
                .Field("count", "Count", &Hooked::Count)
                .Field("amount", "Amount", &Hooked::Amount);
        }
    };

    template <>
    struct TypeDescription<Holder>
    {
        static constexpr std::string_view kId = "test.holder";
        static constexpr std::string_view kName = "Holder";

        static void Describe(TypeBuilder<Holder>& type)
        {
            type.Facet<ComponentBuilder<Holder>>()
                .Field("mesh", "Mesh", &Holder::Mesh)
                .Field("materials", "Materials", &Holder::Materials);
        }
    };
}

namespace
{
    // Sets another field after the count is assigned
    class HookedPlugin final : public TypePlugin
    {
    public:
        explicit HookedPlugin(int& runs) : m_runs(runs) {}

        bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<Hooked>(); }

        void FieldAssigned(const FieldInfo& field, MutAnyPtr owner, const AssetManager&) const override
        {
            if (field.Key != "count")
                return;

            ++m_runs;
            owner.As<Hooked>().Amount = 9.0f;
        }
    private:
        int& m_runs;
    };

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
        TypePlugins Plugins = MakeTypePlugins();

        Fixture() { LoadAll(Assets); }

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

        // What the editor does once it gave a field of the entity's component a value
        void Finish(const FieldInfo& field)
        {
            Thing.Patch(*field.Owner, [&](MutAnyPtr component) { FinishAssign(Plugins, field, component, Assets); });
        }
    };
}

TEST_CASE_METHOD(Fixture, "Assigning a field keeps the component consistent", "[component edits]")
{
    Thing.Emplace<LightComponent>(LightComponent{ .InnerConeDegrees = 50.0f, .OuterConeDegrees = 30.0f });

    Finish(Field(Type("light"), "innerCone"));

    CHECK(Thing.Get<LightComponent>().InnerConeDegrees == 30.0f);
}

TEST_CASE_METHOD(Fixture, "The plugin of a type is told of a field the editor assigns, and not of one that is only read", "[component edits]")
{
    int runs = 0;
    std::vector<std::unique_ptr<TypePlugin>> plugins;
    plugins.push_back(std::make_unique<HookedPlugin>(runs));
    Plugins = TypePlugins(std::move(plugins));

    const TypeInfo* hooked = Registry.Register<Hooked>();
    REQUIRE(hooked);
    Thing.Emplace(*hooked);

    const auto read = [&](int32_t count)
    {
        Thing.Patch(*hooked, [&](MutAnyPtr component) { Field(*hooked, "count").Read(count, component, FieldReadContext{}); });
    };

    SECTION("Reading a file doesn't tell it")
    {
        read(6);
        CHECK(runs == 0);
    }

    SECTION("Assigning does, and it sets other fields too")
    {
        read(9);
        Finish(Field(*hooked, "count"));

        CHECK(runs == 1);
        CHECK(Thing.Find(*hooked).As<Hooked>().Amount == 9.0f);
    }

    SECTION("Another field sets nothing")
    {
        Finish(Field(*hooked, "amount"));
        CHECK(runs == 0);
        CHECK(Thing.Find(*hooked).As<Hooked>().Amount == 2.5f);
    }
}

TEST_CASE_METHOD(Fixture, "A camera's far clip stays beyond its near clip", "[component edits]")
{
    const TypeInfo& camera = Type("camera");

    // Not an entity's: the editor draws on a copy and runs the hooks on that
    CameraComponent value{ .NearClip = 20.0f, .FarClip = 5.0f };
    FinishAssign(Plugins, Field(camera, "near"), &value, Assets);

    CHECK(value.NearClip == 20.0f);
    CHECK(value.FarClip > value.NearClip);
}

TEST_CASE_METHOD(Fixture, "Presets set up a component", "[component edits]")
{
    const auto preset = [](const TypeInfo& type, std::string_view name) -> const ComponentPreset&
    {
        const std::vector<ComponentPreset>& presets = ComponentHintsOf(type).Presets;
        const auto found = std::ranges::find(presets, name, &ComponentPreset::Name);
        REQUIRE(found != presets.end());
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

TEST_CASE_METHOD(Fixture, "A drop on a list sets its first element, which an empty one gets", "[component edits]")
{
    const TypeInfo* holder = Registry.Register<Holder>();
    REQUIRE(holder);
    Thing.Emplace(*holder);

    const MaterialID material = Assets.Database().Find<Material>("thing.mat");
    const FieldInfo& materials = Field(*holder, "materials");

    CHECK(AssignAsset(Plugins, Field(*holder, "mesh"), Thing, Assets.Database().Find<Mesh>("thing.obj"), Assets));
    CHECK(Thing.Find(*holder).As<Holder>().Mesh);

    // An asset of another type is refused, and leaves no element behind
    CHECK_FALSE(AssignAsset(Plugins, materials, Thing, Assets.Database().Find<Mesh>("thing.obj"), Assets));
    CHECK(Thing.Find(*holder).As<Holder>().Materials.empty());

    CHECK(AssignAsset(Plugins, materials, Thing, material, Assets));
    CHECK(Thing.Find(*holder).As<Holder>().Materials == std::vector<MaterialID>{ material });

    Thing.Patch(*holder, [](MutAnyPtr component) { component.As<Holder>().Materials.assign(2, {}); });
    CHECK(AssignAsset(Plugins, materials, Thing, material, Assets));
    CHECK(Thing.Find(*holder).As<Holder>().Materials == std::vector<MaterialID>{ material, {} });
}

TEST_CASE_METHOD(Fixture, "Dropped assets find their field", "[component edits]")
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

        // The type alone answers it too
        CHECK(FindDropField(renderer, TypeOf<Material>()) == drop);
        CHECK_FALSE(FindDropField(Type("light"), TypeOf<Material>()));

        // The mesh makes entities, it isn't set on one
        CHECK_FALSE(FindDropField(Registry, Thing, TypeOf<Mesh>()));
    }

    SECTION("Assigning a mesh sets the materials its import made, and pads the list to the slots")
    {
        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));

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
        REQUIRE(AssignAsset(Plugins, *drop, Thing, material, Assets));

        REQUIRE(component.MaterialAssets.size() == 2);
        CHECK(component.MaterialAssets[0] == material);
        CHECK(component.MaterialAssets[1] == wood);

        // Assigning the mesh again replaces what was picked
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));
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

        CHECK(AssignAsset(Plugins, spawn, entity, mesh, fresh));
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
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == std::vector{ MaterialID{}, wood });
    }

    SECTION("A mesh without materials of its own sizes the list to its slot and leaves it empty")
    {
        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("thing.obj"), Assets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == std::vector<MaterialID>(1));
    }

    SECTION("A row of the import settings that is none leaves its slot empty")
    {
        const MeshID two = Assets.Database().Find<Mesh>("two.obj");
        REQUIRE(Assets.PatchSettings<ObjImporter>(two, [](ObjImporter& settings) { settings.Materials.Assets["stone"] = {}; }));

        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, Thing, two, Assets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == std::vector{ MaterialID{}, Assets.Database().As<Material>(AssetID::FromName(two, "wood")) });
    }

    SECTION("Changing a row leaves the renderers that were assigned before as they are")
    {
        const MeshID two = Assets.Database().Find<Mesh>("two.obj");
        const MaterialID own = Assets.Database().Find<Material>("thing.mat");
        const MaterialID stone = Assets.Database().As<Material>(AssetID::FromName(two, "stone"));

        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, Thing, two, Assets));

        REQUIRE(Assets.PatchSettings<ObjImporter>(two, [&](ObjImporter& settings) { settings.Materials.Assets["stone"] = own; }));

        const Entity after = World.CreateEntity("After");
        after.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, after, two, Assets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets.at(0) == stone);
        CHECK(after.Get<MeshRendererComponent>().MaterialAssets.at(0) == own);
    }

    SECTION("Clearing the mesh leaves the materials as they were")
    {
        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Assets));
        const std::vector<MaterialID> before = Thing.Get<MeshRendererComponent>().MaterialAssets;

        Thing.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MeshAsset = {}; });
        Finish(spawn);

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == before);
    }

    SECTION("A drop is one write, and what the field already holds or a refused drop is none")
    {
        Thing.Emplace(renderer);
        const MeshID two = Assets.Database().Find<Mesh>("two.obj");

        {
            const crimson::tests::SceneWriteCounter counter(World);

            // The mesh and the materials its import made are one patch
            REQUIRE(AssignAsset(Plugins, spawn, Thing, two, Assets));
            CHECK(counter.Writes(renderer) == 1);

            // The same mesh again sets what it already holds
            CHECK_FALSE(AssignAsset(Plugins, spawn, Thing, two, Assets));
            CHECK(counter.Writes(renderer) == 1);
        }

        // An asset of another type is refused, by an empty list too
        Thing.Patch<MeshRendererComponent>([](MeshRendererComponent& component) { component.MaterialAssets.clear(); });
        const crimson::tests::SceneWriteCounter counter(World);

        const FieldInfo* drop = FindDropField(Registry, Thing, TypeOf<Material>());
        REQUIRE(drop);
        CHECK_FALSE(AssignAsset(Plugins, *drop, Thing, two, Assets));
        CHECK(counter.Writes() == 0);
    }

    SECTION("A drop on an empty list adds the first element")
    {
        Thing.Emplace(renderer);

        const MaterialID material = Assets.Database().Find<Material>("thing.mat");
        const FieldInfo* drop = FindDropField(Registry, Thing, TypeOf<Material>());
        REQUIRE(drop);
        REQUIRE(AssignAsset(Plugins, *drop, Thing, material, Assets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == std::vector{ material });
    }
}

TEST_CASE("A mesh of a model that is assigned by hand has its slots filled from the model", "[component edits]")
{
    TempFolder temp;

    Model model = Triangle();
    model.Json["materials"] = nlohmann::json::array({ { { "name", "A" } }, { { "name", "B" } } });
    UseMaterials(model, { 1, 0 });
    AddNode(model, { { "mesh", 0 } });
    temp.Write("model.glb", Glb(model));

    ProjectRuntime runtime{ GetEngineResources(), temp.Path() };
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const AssetDatabase& database = assets.Database();
    const AssetID source = database.FindId("model.glb");
    const MeshID mesh = database.As<Mesh>(database.Output(source, "tri"));
    const MaterialID a = database.As<Material>(database.Output(source, "A"));
    const MaterialID b = database.As<Material>(database.Output(source, "B"));
    REQUIRE(mesh);
    REQUIRE(a);
    REQUIRE(b);

    MeshRendererComponent renderer{ .MeshAsset = mesh };
    FinishAssign(MakeTypePlugins(), Fixture::Field(TypeOf<MeshRendererComponent>(), "mesh"), &renderer, assets);

    CHECK(renderer.MaterialAssets == std::vector{ b, a });
}
