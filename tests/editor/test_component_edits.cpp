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
#include <crimson/bootstrap/engine.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/reflection/type_builder.hpp>
#include <crimson/reflection/type_registry.hpp>

#include "crimson/editor/asset_editor.hpp"
#include "crimson/editor/component_edits.hpp"
#include "crimson/editor/edit_history.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/scene_editor.hpp"
#include "crimson/editor/selection.hpp"

#include "support/asset_loading.hpp"
#include "support/gltf_files.hpp"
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

    void Describe(ComponentBuilder<Hooked>& hooked)
    {
        hooked.Named("test.hooked", "Hooked")
            .Export("count", &Hooked::Count)
            .Export("amount", &Hooked::Amount);
    }

    // A mesh, and a list of materials that nothing gives slots
    struct Holder
    {
        MeshID Mesh;
        std::vector<MaterialID> Materials;
    };

    void Describe(ComponentBuilder<Holder>& holder)
    {
        holder.Named("test.holder", "Holder")
            .Export("mesh", &Holder::Mesh)
            .Export("materials", &Holder::Materials);
    }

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

    // The editors of a scene and the assets, without a session
    struct Editors
    {
        Editors(Scene& scene, AssetManager& assets) : ForScene(scene, &History, assets, Selected), ForAssets(assets, History, {}, {}) {}

        EditHistory History;
        Selection Selected;
        SceneEditor ForScene;
        AssetEditor ForAssets;
    };

    struct Fixture : ProjectFiles
    {
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        TypeRegistry& Registry = Runtime.Types();
        Scene World;
        Entity Thing = World.CreateEntity("Thing");
        TypePlugins Plugins = MakeTypePlugins();
        Editors Edits{ World, Assets };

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
            Thing.Patch(*field.Owner, [&](MutAnyPtr component) { FinishAssign(Plugins, field, component, Edits.ForAssets); });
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
        Thing.Patch(*hooked, [&](MutAnyPtr component) { Field(*hooked, "count").In(component).As<int32_t>() = count; });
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
    FinishAssign(Plugins, Field(camera, "near"), &value, Edits.ForAssets);

    CHECK(value.NearClip == 20.0f);
    CHECK(value.FarClip > value.NearClip);
}

TEST_CASE_METHOD(Fixture, "Presets set up a component", "[component edits]")
{
    const auto preset = [](const TypeInfo& type, std::string_view name) -> const ComponentPreset&
    {
        const std::vector<ComponentPreset>& presets = ComponentOf(type)->Presets;
        const auto found = std::ranges::find(presets, name, &ComponentPreset::Name);
        REQUIRE(found != presets.end());
        return *found;
    };

    const auto make = [&](const TypeInfo& type, const ComponentPreset& chosen)
    {
        AnyValue value = AnyValue::New(type);
        value.Patch([&](MutAnyPtr component) { chosen.Apply(component, Assets.Database()); });
        return value;
    };

    SECTION("A light's type")
    {
        const TypeInfo& light = Type("light");
        CHECK(preset(light, "Directional").Menu == "Light");

        const AnyValue made = make(light, preset(light, "Directional"));
        CHECK(made.View().As<LightComponent>().Type == LightType::Directional);
    }

    SECTION("A camera")
    {
        const TypeInfo& camera = Type("camera");
        CHECK(preset(camera, "Camera").Menu.empty()); // an item of Create itself

        const AnyValue made = make(camera, preset(camera, "Camera"));
        CHECK(made.View().As<CameraComponent>() == CameraComponent{});
    }

    SECTION("A built-in mesh")
    {
        const TypeInfo& renderer = Type("meshRenderer");
        CHECK(preset(renderer, "Cube").Menu == "3D Object");

        const AnyValue made = make(renderer, preset(renderer, "Cube"));

        CHECK(made.View().As<MeshRendererComponent>().MeshAsset == Assets.Database().Find<Mesh>("engine/meshes/SM_Cube.obj"));
    }
}

TEST_CASE_METHOD(Fixture, "A drop on a list sets its first element, which an empty one gets", "[component edits]")
{
    const TypeInfo* holder = Registry.Register<Holder>();
    REQUIRE(holder);
    Thing.Emplace(*holder);

    const MaterialID material = Assets.Database().Find<Material>("thing.mat");
    const FieldInfo& materials = Field(*holder, "materials");

    CHECK(AssignAsset(Plugins, Field(*holder, "mesh"), Thing, Assets.Database().Find<Mesh>("thing.obj"), Edits.ForScene, Edits.ForAssets));
    CHECK(Thing.Find(*holder).As<Holder>().Mesh);

    // An asset of another type is refused, and leaves no element behind
    CHECK_FALSE(AssignAsset(Plugins, materials, Thing, Assets.Database().Find<Mesh>("thing.obj"), Edits.ForScene, Edits.ForAssets));
    CHECK(Thing.Find(*holder).As<Holder>().Materials.empty());

    CHECK(AssignAsset(Plugins, materials, Thing, material, Edits.ForScene, Edits.ForAssets));
    CHECK(Thing.Find(*holder).As<Holder>().Materials == std::vector<MaterialID>{ material });

    Thing.Patch(*holder, [](MutAnyPtr component) { component.As<Holder>().Materials.assign(2, {}); });
    CHECK(AssignAsset(Plugins, materials, Thing, material, Edits.ForScene, Edits.ForAssets));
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
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Edits.ForScene, Edits.ForAssets));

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
        REQUIRE(AssignAsset(Plugins, *drop, Thing, material, Edits.ForScene, Edits.ForAssets));

        REQUIRE(component.MaterialAssets.size() == 2);
        CHECK(component.MaterialAssets[0] == material);
        CHECK(component.MaterialAssets[1] == wood);

        // Assigning the mesh again replaces what was picked
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Edits.ForScene, Edits.ForAssets));
        CHECK(component.MaterialAssets == std::vector{ stone, wood });
    }

    SECTION("What is assigned is loaded, with what it refers to")
    {
        ProjectRuntime freshRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& fresh = freshRuntime.Assets();
        const MeshID mesh = fresh.Database().Find<Mesh>("two.obj");
        const MaterialID stone = fresh.Database().As<Material>(fresh.Database().Output(mesh, "stone"));
        REQUIRE(stone);

        World.Clear();
        const Entity entity = World.CreateEntity("Loaded");
        entity.Emplace(renderer);

        Editors edits(World, fresh);
        CHECK(AssignAsset(Plugins, spawn, entity, mesh, edits.ForScene, edits.ForAssets));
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
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Edits.ForScene, Edits.ForAssets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == std::vector{ MaterialID{}, wood });
    }

    SECTION("A mesh without materials of its own sizes the list to its slot and leaves it empty")
    {
        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("thing.obj"), Edits.ForScene, Edits.ForAssets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == std::vector<MaterialID>(1));
    }

    SECTION("A row of the import settings that is none leaves its slot empty")
    {
        const MeshID two = Assets.Database().Find<Mesh>("two.obj");
        REQUIRE(Assets.PatchSettings<ObjImporter>(two, [](ObjImporter& settings) { settings.Materials["stone"] = {}; }));

        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, Thing, two, Edits.ForScene, Edits.ForAssets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == std::vector{ MaterialID{}, Assets.Database().As<Material>(AssetID::FromName(two, "wood")) });
    }

    SECTION("Changing a row leaves the renderers that were assigned before as they are")
    {
        const MeshID two = Assets.Database().Find<Mesh>("two.obj");
        const MaterialID own = Assets.Database().Find<Material>("thing.mat");
        const MaterialID stone = Assets.Database().As<Material>(AssetID::FromName(two, "stone"));

        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, Thing, two, Edits.ForScene, Edits.ForAssets));

        REQUIRE(Assets.PatchSettings<ObjImporter>(two, [&](ObjImporter& settings) { settings.Materials["stone"] = own; }));

        const Entity after = World.CreateEntity("After");
        after.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, after, two, Edits.ForScene, Edits.ForAssets));

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets.at(0) == stone);
        CHECK(after.Get<MeshRendererComponent>().MaterialAssets.at(0) == own);
    }

    SECTION("Clearing the mesh leaves the materials as they were")
    {
        Thing.Emplace(renderer);
        REQUIRE(AssignAsset(Plugins, spawn, Thing, Assets.Database().Find<Mesh>("two.obj"), Edits.ForScene, Edits.ForAssets));
        const std::vector<MaterialID> before = Thing.Get<MeshRendererComponent>().MaterialAssets;

        Thing.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MeshAsset = {}; });
        Finish(spawn);

        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets == before);
    }

    SECTION("A drop is one step, and what the field already holds or a refused drop is none")
    {
        Thing.Emplace(renderer);
        const MeshID two = Assets.Database().Find<Mesh>("two.obj");

        // The mesh and the materials its import made are one change
        REQUIRE(AssignAsset(Plugins, spawn, Thing, two, Edits.ForScene, Edits.ForAssets));
        REQUIRE(Edits.History.Commit());
        CHECK(Edits.History.UndoLabel() == "Assign Mesh");

        // The same mesh again sets what it already holds
        CHECK_FALSE(AssignAsset(Plugins, spawn, Thing, two, Edits.ForScene, Edits.ForAssets));
        CHECK_FALSE(Edits.History.Commit());

        REQUIRE(Edits.History.Undo());
        CHECK_FALSE(Thing.Get<MeshRendererComponent>().MeshAsset);
        CHECK(Thing.Get<MeshRendererComponent>().MaterialAssets.empty());

        // An asset of another type is refused, by an empty list too
        const FieldInfo* drop = FindDropField(Registry, Thing, TypeOf<Material>());
        REQUIRE(drop);
        CHECK_FALSE(AssignAsset(Plugins, *drop, Thing, two, Edits.ForScene, Edits.ForAssets));
        CHECK_FALSE(Edits.History.Commit());
    }

    SECTION("A drop on an empty list adds the first element")
    {
        Thing.Emplace(renderer);

        const MaterialID material = Assets.Database().Find<Material>("thing.mat");
        const FieldInfo* drop = FindDropField(Registry, Thing, TypeOf<Material>());
        REQUIRE(drop);
        REQUIRE(AssignAsset(Plugins, *drop, Thing, material, Edits.ForScene, Edits.ForAssets));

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

    ProjectRuntime runtime{ GetEngineResources(), RegisterEngineTypes, temp.Path() };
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
    Scene scene;
    Editors edits(scene, assets);
    FinishAssign(MakeTypePlugins(), Fixture::Field(TypeOf<MeshRendererComponent>(), "mesh"), &renderer, edits.ForAssets);

    CHECK(renderer.MaterialAssets == std::vector{ b, a });
}
