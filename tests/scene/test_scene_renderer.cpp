#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <span>
#include <string_view>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/gpu/gpu_assets.hpp>
#include <crimson/scene/scene_renderer.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>

#include "support/asset_loading.hpp"
#include "support/fake_gpu.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::FakeGpuResourceManager;
using crimson::tests::FakeRenderer;
using crimson::tests::LoadAll;
using crimson::tests::SaveImportSettings;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;
using Catch::Approx;

namespace
{
    constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";
    constexpr std::string_view kSlotsObj = "mtllib slots.mtl\nv 0 0 0\nv 1 0 0\nv 0 2 0\nusemtl Paint\nf 1 2 3\n";
    constexpr std::string_view kSlotsMtl = "newmtl Paint\nKd 1 0 0\n";
    constexpr std::string_view kMaterial = R"({ "shader": "engine/shaders/S_Lit.hlsl" })";
    constexpr std::string_view kBrokenMaterial = R"({ "shader": "engine/shaders/S_Nothing.hlsl" })";

    // The project's files, there before the assets are scanned
    struct ProjectFiles
    {
        ProjectFiles()
        {
            Temp.Write("tri.obj", kTriangleObj);
            Temp.Write("slots.obj", kSlotsObj);
            Temp.Write("slots.mtl", kSlotsMtl);
            Temp.Write("mine.mat", kMaterial);
            Temp.Write("other.mat", kMaterial);
            Temp.Write("broken.mat", kBrokenMaterial);
            Temp.Write("tone_map.mat", kMaterial);
            Temp.Write("outline.mat", kMaterial);
        }

        TempFolder Temp;
    };

    struct Fixture : ProjectFiles
    {
        explicit Fixture(ShadowAtlasSettings atlas = {}) : Subject(Gpu, Renderer, Resources, Assets.Database(), atlas)
        {
            // Drawing never loads what it draws, so what the project has is loaded for the cases
            LoadAll(Assets);
            Resources.Sync();
        }

        FakeGpuResourceManager Gpu;
        FakeRenderer Renderer;
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        GpuAssets Resources{ Assets, Gpu };

        // The renderer's own materials by id, as a project's would be
        MeshID Triangle = Assets.Database().Find<Mesh>("tri.obj");
        MeshID Slots = Assets.Database().Find<Mesh>("slots.obj");
        MaterialID Mine = Assets.Database().Find<Material>("mine.mat");
        MaterialID ToneMap = Assets.Database().Find<Material>("tone_map.mat");
        MaterialID Outline = Assets.Database().Find<Material>("outline.mat");

        SceneRenderer Subject;
        SceneTargets Targets{ Gpu, 64, 64 };
        TextureHandle Mask{ 60, 7 };
        Scene World;
        FrameLighting Lighting;
        PassInfo MainPass{ .Colors = { TextureHandle{ 50, 7 } }, .Depth = TextureHandle{ 51, 7 } };

        // As the frame sees it, so after what changed was synced
        [[nodiscard]] MaterialHandle Handle(MaterialID id)
        {
            Resources.Sync();
            return Resources.Get(id);
        }

        std::vector<const PassRecord*> Record(Entity outlined = {})
        {
            Resources.Sync();

            FrameRecorder frame = Renderer.BeginRecording();
            Subject.BuildLighting(World, frame.Lighting());
            const std::array views{ SceneViewInfo{ MainPass, &Targets, { outlined, Mask } } };
            Subject.Record(frame, World, views);

            Lighting = frame.Lighting();
            Renderer.Submit(std::move(frame));

            std::vector<const PassRecord*> passes;
            for (const PassRecord& pass : Renderer.Submitted->GetPasses())
                passes.push_back(&pass);
            return passes;
        }

        // What the one mesh in the scene drew with, one entry per draw
        std::vector<MaterialHandle> DrawnMaterials()
        {
            std::vector<MaterialHandle> materials;
            for (const DrawItem& draw : Record().back()->GetDraws())
                materials.push_back(draw.Material);
            return materials;
        }
    };

    using PassColors = std::array<TextureHandle, kMaxPassColors>;

    bool DrawsOnlyDepth(const PassRecord& pass, TextureHandle depth)
    {
        return pass.GetInfo().Colors == PassColors{} && pass.GetInfo().Depth == depth;
    }

    bool HasEntry(std::span<const MaterialPropertyEntry> entries, const char* name)
    {
        return std::ranges::any_of(entries, [&](const MaterialPropertyEntry& entry) { return entry.Id == PropertyId(name); });
    }

    // Draws the triangle with the project material "mine", unless told otherwise
    Entity AddMesh(Fixture& fixture, const char* name, Entity parent = {}, bool castsShadows = true)
    {
        const Entity entity = fixture.World.CreateEntity(name, parent ? parent : fixture.World.GetRoot());
        entity.Emplace<MeshRendererComponent>();
        entity.Patch<MeshRendererComponent>([&](MeshRendererComponent& renderer)
        {
            renderer.CastsShadows = castsShadows;
            renderer.MeshAsset = fixture.Triangle;
            renderer.MaterialAssets = { fixture.Mine };
        });
        return entity;
    }

    Entity AddLight(Scene& scene, LightType type, bool castsShadow)
    {
        const Entity entity = scene.CreateEntity("Light");
        entity.Emplace<LightComponent>(LightComponent{ .Type = type, .CastsShadow = castsShadow });
        return entity;
    }
}

TEST_CASE("The shadow atlas is created, handed to the renderer and freed", "[scene renderer]")
{
    const TempFolder temp;
    FakeGpuResourceManager gpu;
    FakeRenderer renderer;

    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        GpuAssets resources(assets, gpu);
        resources.Sync();
        const int textures = gpu.LiveTextures;

        const SceneRenderer sceneRenderer(gpu, renderer, resources, assets.Database());
        CHECK(sceneRenderer.GetShadowAtlas());
        CHECK(renderer.ShadowAtlas == sceneRenderer.GetShadowAtlas());
        CHECK(gpu.LiveTextures == textures + 1);
    }

    CHECK(gpu.NothingAlive());
}

TEST_CASE("Outline resources and the targets of a view are freed too", "[scene renderer]")
{
    const TempFolder temp;
    temp.Write("outline.mat", kMaterial);
    FakeGpuResourceManager gpu;
    FakeRenderer renderer;

    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        GpuAssets resources(assets, gpu);
        resources.Sync();

        SceneRenderer sceneRenderer(gpu, renderer, resources, assets.Database());
        const int meshes = gpu.LiveVertexBuffers;
        const int textures = gpu.LiveTextures;

        sceneRenderer.SetOutlineMaterial(assets.Database().Find<Material>("outline.mat"));
        CHECK(gpu.LiveVertexBuffers == meshes + 1);

        SceneTargets targets(gpu, 64, 64);
        targets.Resize(32, 32);
        CHECK(gpu.LiveTextures == textures + 2); // the color and the depth, once each
    }

    CHECK(gpu.NothingAlive());
}

TEST_CASE("Lighting comes from the active lights' transforms", "[scene renderer]")
{
    Fixture fixture;

    SECTION("A light points along its -Z axis, from where its parents put it")
    {
        const Entity parent = fixture.World.CreateEntity("Parent");
        parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });

        const Entity light = fixture.World.CreateEntity("Light", parent);
        light.Emplace<LightComponent>();
        light.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(0.0f, 2.0f, 0.0f); });
        light.Patch<TransformComponent>([&](TransformComponent& c) { c.Rotation = glm::quat(glm::radians(glm::vec3(-90.0f, 0.0f, 0.0f))); });

        fixture.Record();

        REQUIRE(fixture.Lighting.Lights.size() == 1);
        CHECK(fixture.Lighting.Lights[0].Position == glm::vec3(1.0f, 2.0f, 0.0f));
        CHECK(fixture.Lighting.Lights[0].Direction.y == Approx(-1.0f));
    }

    SECTION("Cone angles turn into radians")
    {
        const Entity light = fixture.World.CreateEntity("Light");
        light.Emplace<LightComponent>(LightComponent{ .Type = LightType::Spot, .InnerConeDegrees = 90.0f, .OuterConeDegrees = 180.0f });

        fixture.Record();

        REQUIRE(fixture.Lighting.Lights.size() == 1);
        CHECK(fixture.Lighting.Lights[0].InnerConeAngle == Approx(glm::half_pi<float>()));
        CHECK(fixture.Lighting.Lights[0].OuterConeAngle == Approx(glm::pi<float>()));
    }

    SECTION("An inactive light is left out")
    {
        const Entity light = AddLight(fixture.World, LightType::Point, true);
        light.Emplace<InactiveComponent>();

        fixture.Record();

        CHECK(fixture.Lighting.Lights.empty());
        CHECK(fixture.Lighting.Shadows.empty());
    }

    SECTION("It doesn't pile up between frames")
    {
        AddLight(fixture.World, LightType::Spot, true);

        fixture.Record();
        fixture.Record();

        CHECK(fixture.Lighting.Lights.size() == 1);
        CHECK(fixture.Lighting.Shadows.size() == 1);
    }
}

TEST_CASE("One pass draws every shadow view, then comes the main pass", "[scene renderer]")
{
    Fixture fixture;

    AddLight(fixture.World, LightType::Directional, true);
    AddLight(fixture.World, LightType::Point, true);
    AddLight(fixture.World, LightType::Spot, false);

    AddMesh(fixture, "Caster");
    AddMesh(fixture, "Non-caster", {}, false);

    const std::vector<const PassRecord*> passes = fixture.Record();
    const std::span<const FrameView> views = fixture.Renderer.Submitted->GetViews();

    REQUIRE(passes.size() == 2);
    REQUIRE(fixture.Lighting.Shadows.size() == 1 + 6);

    // The pass clears the whole atlas, its views keep to their tiles
    const PassRecord& shadows = *passes[0];
    CHECK(std::string_view(shadows.GetInfo().Name) == "Shadows");
    CHECK(DrawsOnlyDepth(shadows, fixture.Subject.GetShadowAtlas()));
    CHECK_FALSE(shadows.GetInfo().Viewport);
    CHECK(HasClearFlag(shadows.GetInfo().Clear.Flags, ClearFlags::Depth));

    // The caster once in every view, in the order of the views
    REQUIRE(shadows.GetDraws().size() == fixture.Lighting.Shadows.size());

    for (size_t i = 0; i < shadows.GetDraws().size(); ++i)
    {
        CAPTURE(i);
        const DrawItem& draw = shadows.GetDraws()[i];
        const ShadowView& shadow = fixture.Lighting.Shadows[i];

        // The caster's own material, in its depth version, so its shader decides its shape in the shadow too
        CHECK(draw.Material == fixture.Handle(fixture.Mine));
        CHECK(draw.Variant == ShaderVariant::Depth);

        REQUIRE(draw.View.Index() < views.size());
        CHECK(draw.View != shadows.GetView());
        CHECK(views[draw.View.Index()].View.ViewProj == shadow.Shadow.ViewProj);

        REQUIRE(views[draw.View.Index()].Viewport);
        CHECK(views[draw.View.Index()].Viewport->X == shadow.Viewport.X);
        CHECK(views[draw.View.Index()].Viewport->Y == shadow.Viewport.Y);
        CHECK(views[draw.View.Index()].Viewport->Width == shadow.Viewport.Width);
    }

    const PassRecord& main = *passes.back();
    CHECK(main.GetInfo().Colors == fixture.MainPass.Colors);
    CHECK(main.GetInfo().Depth == fixture.Targets.Depth());
    REQUIRE(main.GetDraws().size() == 2);
    CHECK(main.GetDraws()[0].Material == fixture.Handle(fixture.Mine));
    CHECK(main.GetDraws()[1].Material == fixture.Handle(fixture.Mine));
    CHECK(main.GetDraws()[0].Variant == ShaderVariant::Main);
    CHECK(main.GetDraws()[0].View == main.GetView());
}

TEST_CASE("Without shadowed lights there is no shadow pass", "[scene renderer]")
{
    Fixture fixture;

    AddLight(fixture.World, LightType::Point, false);
    AddMesh(fixture, "Caster");

    const std::vector<const PassRecord*> passes = fixture.Record();

    REQUIRE(passes.size() == 1);
    CHECK(std::string_view(passes[0]->GetInfo().Name) == "Scene");
}

TEST_CASE("Shadowed lights are limited by the atlas, not by the frame's passes", "[scene renderer]")
{
    // 256 tiles, far more than a frame has passes
    const LogCounter warnings(LogLevel::Warn, "[Shadows]");
    Fixture fixture(ShadowAtlasSettings{ .AtlasSize = 8192, .TileSize = 512 });

    fixture.Subject.SetToneMapMaterial(fixture.ToneMap);
    fixture.Subject.SetOutlineMaterial(fixture.Outline);

    // Six views each. 42 fill 252 of the tiles, and the last two don't fit in the 4 that are left.
    constexpr uint32_t kLights = 44;
    constexpr uint32_t kShadowed = 42;
    for (uint32_t i = 0; i < kLights; ++i)
        AddLight(fixture.World, LightType::Point, true);

    const Entity entity = AddMesh(fixture, "Mesh");

    const LogCounter noRoom(LogLevel::Warn, "No room for more shadows");
    const std::vector<const PassRecord*> passes = fixture.Record(entity);
    fixture.Record(entity);

    REQUIRE(fixture.Lighting.Shadows.size() == kShadowed * 6);

    for (uint32_t i = 0; i < kLights; ++i)
    {
        CAPTURE(i);
        CHECK((fixture.Lighting.Lights[i].ShadowIndex >= 0) == (i < kShadowed));
    }

    REQUIRE(passes.size() == 5);
    CHECK(std::string_view(passes[0]->GetInfo().Name) == "Shadows");
    CHECK(std::string_view(passes[1]->GetInfo().Name) == "Outline Mask");
    CHECK(std::string_view(passes[2]->GetInfo().Name) == "Scene");
    CHECK(std::string_view(passes[3]->GetInfo().Name) == "Tone Mapping");
    CHECK(std::string_view(passes[4]->GetInfo().Name) == "Outline");

    CHECK(passes[0]->GetDraws().size() == kShadowed * 6);

    // Only the full atlas is worth a warning, said when it starts and not on every frame
    CHECK(noRoom.Count() == 1);
    CHECK(warnings.Count() == 1);
}

TEST_CASE("64 point lights are all shadowed in an atlas with room for them", "[scene renderer]")
{
    // 576 tiles for 384 views
    Fixture fixture(ShadowAtlasSettings{ .AtlasSize = 12288, .TileSize = 512 });

    constexpr uint32_t kLights = 64;
    for (uint32_t i = 0; i < kLights; ++i)
        AddLight(fixture.World, LightType::Point, true);

    AddMesh(fixture, "Mesh");

    const LogCounter warnings(LogLevel::Warn, "[Shadows]");
    const std::vector<const PassRecord*> passes = fixture.Record();

    REQUIRE(passes.size() == 2);
    CHECK(fixture.Lighting.Shadows.size() == kLights * 6);
    CHECK(passes[0]->GetDraws().size() == kLights * 6);

    for (const Light& light : fixture.Lighting.Lights)
        CHECK(light.ShadowIndex >= 0);

    CHECK(warnings.Count() == 0);
}

TEST_CASE("Only active, loaded meshes are drawn", "[scene renderer]")
{
    Fixture fixture;

    AddMesh(fixture, "Drawn");

    const Entity inactive = AddMesh(fixture, "Inactive");
    inactive.Emplace<InactiveComponent>();

    const Entity parent = fixture.World.CreateEntity("Inactive parent");
    parent.Emplace<InactiveComponent>();
    AddMesh(fixture, "Inactive child", parent);

    const Entity notLoaded = AddMesh(fixture, "Not loaded");
    fixture.Temp.Write("gone.obj", kTriangleObj);
    fixture.Assets.Refresh();
    LoadAll(fixture.Assets);
    const MeshID gone = fixture.Assets.Database().Find<Mesh>("gone.obj");
    notLoaded.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MeshAsset = gone; });
    REQUIRE(fixture.Assets.Delete(gone));

    const std::vector<const PassRecord*> passes = fixture.Record();

    REQUIRE(passes.size() == 1);
    CHECK(passes[0]->GetDraws().size() == 1);
}

TEST_CASE("A draw's object is its world transform", "[scene renderer]")
{
    Fixture fixture;

    const Entity entity = AddMesh(fixture, "Moved");
    entity.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });

    const std::vector<const PassRecord*> passes = fixture.Record();

    REQUIRE(passes.size() == 1);
    REQUIRE(passes[0]->GetDraws().size() == 1);

    const GpuObject& object = fixture.Renderer.Submitted->GetObjects()[passes[0]->GetDraws()[0].Object.Index()];
    CHECK(glm::vec3(object.Transform[3]) == glm::vec3(1.0f, 2.0f, 3.0f));
}

TEST_CASE("Outlining adds a mask pass and a full screen draw", "[scene renderer]")
{
    Fixture fixture;
    fixture.Subject.SetOutlineMaterial(fixture.Outline);

    const Entity parent = AddMesh(fixture, "Parent");
    AddMesh(fixture, "Child", parent);
    const Entity other = AddMesh(fixture, "Other");

    SECTION("Nothing selected")
    {
        const std::vector<const PassRecord*> passes = fixture.Record();

        REQUIRE(passes.size() == 1);
        CHECK(passes[0]->GetDraws().size() == 3);
    }

    SECTION("The selected entity's children are outlined with it")
    {
        const std::vector<const PassRecord*> passes = fixture.Record(parent);

        REQUIRE(passes.size() == 3);

        const PassRecord& mask = *passes[0];
        CHECK(DrawsOnlyDepth(mask, fixture.Mask));
        REQUIRE(mask.GetDraws().size() == 2);
        CHECK(mask.GetDraws()[0].Material == fixture.Handle(fixture.Mine));
        CHECK(mask.GetDraws()[0].Variant == ShaderVariant::Depth);

        const PassRecord& main = *passes[1];
        REQUIRE(main.GetDraws().size() == 3);
        CHECK(main.GetInfo().Colors == fixture.MainPass.Colors);
        CHECK(main.GetInfo().Depth == fixture.Targets.Depth());

        const PassRecord& outline = *passes[2];
        REQUIRE(outline.GetDraws().size() == 1);
        CHECK(outline.GetDraws()[0].Material == fixture.Handle(fixture.Outline));
        CHECK(outline.GetInfo().Colors == fixture.MainPass.Colors);
        CHECK_FALSE(outline.GetInfo().Depth);
    }

    SECTION("A selected entity without a mesh of its own, or below it, adds nothing")
    {
        const Entity empty = fixture.World.CreateEntity("Empty");
        CHECK(fixture.Record(empty).size() == 1);
    }

    SECTION("An entity that was destroyed while selected adds nothing")
    {
        fixture.World.DestroyEntity(other);
        CHECK(fixture.Record(other).size() == 1);
    }
}

TEST_CASE("Tone mapping renders the scene to an HDR target first", "[scene renderer]")
{
    Fixture fixture;
    fixture.Subject.SetToneMapMaterial(fixture.ToneMap);
    fixture.Subject.SetOutlineMaterial(fixture.Outline);

    const Entity entity = AddMesh(fixture, "Mesh");

    SECTION("The output only gets the tone mapped picture")
    {
        const std::vector<const PassRecord*> passes = fixture.Record();
        REQUIRE(passes.size() == 2);

        CHECK(passes[0]->GetInfo().Colors == PassColors{ fixture.Targets.Color() });
        CHECK(passes[0]->GetInfo().Depth == fixture.Targets.Depth());
        CHECK(passes[0]->GetDraws().size() == 1);

        CHECK(passes[1]->GetInfo().Colors == fixture.MainPass.Colors);
        CHECK_FALSE(passes[1]->GetInfo().Depth);
        REQUIRE(passes[1]->GetDraws().size() == 1);
        CHECK(passes[1]->GetDraws()[0].Material == fixture.Handle(fixture.ToneMap));
    }

    SECTION("The outline goes after it")
    {
        const std::vector<const PassRecord*> passes = fixture.Record(entity);
        REQUIRE(passes.size() == 4);

        CHECK(passes[0]->GetDraws()[0].Variant == ShaderVariant::Depth);
        CHECK(passes[2]->GetDraws()[0].Material == fixture.Handle(fixture.ToneMap));
        CHECK(passes[3]->GetDraws()[0].Material == fixture.Handle(fixture.Outline));
        CHECK(passes[3]->GetInfo().Colors == fixture.MainPass.Colors);
        CHECK_FALSE(passes[3]->GetInfo().Depth);
    }

    SECTION("Exposure and the tone mapper go with the tone map draw")
    {
        fixture.Subject.SetToneMapping(2.0f, ToneMapper::None);

        const std::vector<const PassRecord*> passes = fixture.Record(entity);
        const std::span<const MaterialPropertyEntry> entries = fixture.Renderer.Submitted->GetPropertyEntries(passes[2]->GetDraws()[0].Properties);

        CHECK(HasEntry(entries, "Exposure"));
        CHECK(HasEntry(entries, "ToneMapper"));
        CHECK(HasEntry(entries, "SceneColor"));

        // The material itself keeps its own values
        CHECK(fixture.Gpu.Materials.at(fixture.Handle(fixture.ToneMap).GetRaw()).Updates == 0);
    }
}

TEST_CASE("The scene is depth tested into the view's targets without the tone mapping too", "[scene renderer]")
{
    Fixture fixture;
    AddMesh(fixture, "Mesh");

    const std::vector<const PassRecord*> passes = fixture.Record();
    REQUIRE(passes.size() == 1);
    CHECK(passes[0]->GetInfo().Colors == fixture.MainPass.Colors);
    CHECK(passes[0]->GetInfo().Depth == fixture.Targets.Depth());
}

TEST_CASE("A tone map material that failed to load leaves the scene going straight to the target", "[scene renderer]")
{
    Fixture fixture;
    fixture.Subject.SetToneMapMaterial(MaterialID{});

    AddMesh(fixture, "Mesh");

    const std::vector<const PassRecord*> passes = fixture.Record();
    REQUIRE(passes.size() == 1);
    CHECK(passes[0]->GetInfo().Colors == fixture.MainPass.Colors);
    CHECK(passes[0]->GetInfo().Depth == fixture.Targets.Depth());
}

TEST_CASE("Without an outline material, selecting draws nothing extra", "[scene renderer]")
{
    Fixture fixture;

    SECTION("Never set")
    {
        const Entity entity = AddMesh(fixture, "Selected");
        CHECK(fixture.Record(entity).size() == 1);
    }

    SECTION("It failed to load")
    {
        fixture.Subject.SetOutlineMaterial(MaterialID{});

        const Entity entity = AddMesh(fixture, "Selected");
        CHECK(fixture.Record(entity).size() == 1);
    }
}

TEST_CASE("Passes are named and say what they sample", "[scene renderer]")
{
    Fixture fixture;
    fixture.Subject.SetToneMapMaterial(fixture.ToneMap);
    fixture.Subject.SetOutlineMaterial(fixture.Outline);

    AddLight(fixture.World, LightType::Spot, true);
    const Entity entity = AddMesh(fixture, "Mesh");

    const std::vector<const PassRecord*> passes = fixture.Record(entity);
    REQUIRE(passes.size() == 5);

    CHECK(std::string_view(passes[0]->GetInfo().Name) == "Shadows");
    CHECK(std::string_view(passes[1]->GetInfo().Name) == "Outline Mask");
    CHECK(std::string_view(passes[2]->GetInfo().Name) == "Scene");
    CHECK(std::string_view(passes[3]->GetInfo().Name) == "Tone Mapping");
    CHECK(std::string_view(passes[4]->GetInfo().Name) == "Outline");

    CHECK(passes[2]->GetInfo().Reads[0] == fixture.Subject.GetShadowAtlas());
    CHECK(passes[3]->GetInfo().Reads[0] == fixture.Targets.Color());
    CHECK(passes[4]->GetInfo().Reads[0] == fixture.Mask);
}

TEST_CASE("The scene pass samples the shadow atlas next to what the main pass samples", "[scene renderer]")
{
    constexpr TextureHandle kEnvironment{ 77, 1 };

    Fixture fixture;
    fixture.MainPass.Reads = { kEnvironment };
    AddMesh(fixture, "Mesh");

    const std::vector<const PassRecord*> passes = fixture.Record();
    REQUIRE(passes.size() == 1);

    CHECK(passes[0]->GetInfo().Reads[0] == kEnvironment);
    CHECK(passes[0]->GetInfo().Reads[1] == fixture.Subject.GetShadowAtlas());
}

TEST_CASE("An empty slot draws the default, even with a material of the mesh for it", "[scene renderer]")
{
    Fixture fixture;

    const Entity entity = fixture.World.CreateEntity("Painted");
    entity.Emplace<MeshRendererComponent>(MeshRendererComponent{ .MeshAsset = fixture.Slots });

    const MaterialHandle defaultMaterial = fixture.Handle(engine_materials::Default(fixture.Assets.Database()));
    CHECK(fixture.DrawnMaterials() == std::vector{ defaultMaterial });

    const MaterialID paint = fixture.Assets.Database().As<Material>(fixture.Assets.Database().Output(fixture.Slots, "Paint"));
    REQUIRE(paint);
    CHECK(fixture.Assets.Database().GetInfo(paint)->Path == "slots.obj#Paint");
    CHECK(fixture.DrawnMaterials() == std::vector{ defaultMaterial });

    SECTION("A material the mesh made draws")
    {
        entity.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MaterialAssets = { paint }; });
        CHECK(fixture.DrawnMaterials() == std::vector{ fixture.Handle(paint) });

        // Extracted, and the file deleted, it is still the sub-asset that is drawn, as that stays as it is
        const AssetID extracted = fixture.Assets.Extract(paint, "paint.mat");
        REQUIRE(extracted);
        REQUIRE(fixture.Assets.Delete(extracted));
        CHECK(fixture.DrawnMaterials() == std::vector{ fixture.Handle(paint) });
    }

    SECTION("Any other chosen material stays chosen")
    {
        entity.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MaterialAssets = { fixture.Mine }; });
        CHECK(fixture.DrawnMaterials() == std::vector{ fixture.Handle(fixture.Mine) });
    }
}

TEST_CASE("A material made again draws with its new handle", "[scene renderer]")
{
    Fixture fixture;
    AddMesh(fixture, "Mesh");

    const MaterialHandle before = fixture.DrawnMaterials().front();
    CHECK(before == fixture.Handle(fixture.Mine));

    fixture.Assets.Patch(fixture.Mine, [&](Material& asset) { asset.Shader = fixture.Assets.Database().Find<Shader>("engine/shaders/S_Unlit.hlsl"); });

    const std::vector<MaterialHandle> after = fixture.DrawnMaterials();
    REQUIRE(after.size() == 1);
    CHECK(after[0] == fixture.Handle(fixture.Mine));
    CHECK(after[0] != before);
}

TEST_CASE("A missing material, and one that doesn't load, draw as the missing one", "[scene renderer]")
{
    Fixture fixture;
    const Entity entity = AddMesh(fixture, "Mesh");

    const MaterialHandle missing = fixture.Handle(engine_materials::Missing(fixture.Assets.Database()));
    CHECK(missing != fixture.Handle(engine_materials::Default(fixture.Assets.Database())));

    SECTION("One that was deleted")
    {
        REQUIRE(fixture.Assets.Delete(fixture.Mine));
        CHECK(fixture.DrawnMaterials() == std::vector{ missing });
    }

    SECTION("One that exists but doesn't load")
    {
        entity.Patch<MeshRendererComponent>([&](MeshRendererComponent& renderer) { renderer.MaterialAssets = { fixture.Assets.Database().Find<Material>("broken.mat") }; });
        CHECK(fixture.DrawnMaterials() == std::vector{ missing });
    }

    SECTION("In the shadows and the outline mask too")
    {
        entity.Patch<MeshRendererComponent>([&](MeshRendererComponent& renderer) { renderer.MaterialAssets = { fixture.Assets.Database().Find<Material>("broken.mat") }; });
        AddLight(fixture.World, LightType::Directional, true);
        fixture.Subject.SetOutlineMaterial(fixture.Outline);

        const std::vector<const PassRecord*> passes = fixture.Record(entity);
        REQUIRE(passes.size() == 4);

        for (const PassRecord* pass : { passes[0], passes[1], passes[2] })
        {
            REQUIRE(pass->GetDraws().size() == 1);
            CHECK(pass->GetDraws()[0].Material == missing);
        }
    }
}

TEST_CASE("The tone map and outline draws follow a new material handle", "[scene renderer]")
{
    Fixture fixture;
    fixture.Subject.SetToneMapMaterial(fixture.ToneMap);
    fixture.Subject.SetOutlineMaterial(fixture.Outline);
    fixture.Subject.SetToneMapping(2.0f, ToneMapper::None);

    const Entity entity = AddMesh(fixture, "Mesh");
    const MaterialHandle toneMapBefore = fixture.Handle(fixture.ToneMap);
    const MaterialHandle outlineBefore = fixture.Handle(fixture.Outline);

    for (const MaterialID id : { fixture.ToneMap, fixture.Outline })
    {
        fixture.Assets.Patch(id, [&](Material& asset) { asset.Shader = fixture.Assets.Database().Find<Shader>("engine/shaders/S_Unlit.hlsl"); });
    }

    fixture.Resources.Sync();

    const std::vector<const PassRecord*> passes = fixture.Record(entity);
    REQUIRE(passes.size() == 4);

    const MaterialHandle toneMap = passes[2]->GetDraws()[0].Material;
    CHECK(toneMap == fixture.Handle(fixture.ToneMap));
    CHECK(toneMap != toneMapBefore);

    // The values are the draw's, so a new material has them without being set up
    const std::span<const MaterialPropertyEntry> toneMapEntries = fixture.Renderer.Submitted->GetPropertyEntries(passes[2]->GetDraws()[0].Properties);
    CHECK(HasEntry(toneMapEntries, "SceneColor"));
    CHECK(HasEntry(toneMapEntries, "Exposure"));

    const MaterialHandle outline = passes[3]->GetDraws()[0].Material;
    CHECK(outline == fixture.Handle(fixture.Outline));
    CHECK(outline != outlineBefore);
    CHECK(HasEntry(fixture.Renderer.Submitted->GetPropertyEntries(passes[3]->GetDraws()[0].Properties), "OutlineMask"));
}

TEST_CASE("A reimported mesh draws from its new buffers", "[scene renderer]")
{
    Fixture fixture;
    AddMesh(fixture, "Mesh");

    const auto drawnBuffer = [&] { return fixture.Record().back()->GetDraws().front().VertexBuffer; };

    const VertexBufferHandle before = drawnBuffer();
    CHECK(before == fixture.Resources.Get(fixture.Triangle).VertexBuffer);

    ObjImporter settings = (*fixture.Assets.FindSettings<ObjImporter>(fixture.Triangle));
    settings.FlipV = !settings.FlipV;
    REQUIRE(SaveImportSettings(fixture.Assets, fixture.Triangle, settings));

    const VertexBufferHandle after = drawnBuffer();
    CHECK(after == fixture.Resources.Get(fixture.Triangle).VertexBuffer);
    CHECK(after != before);
}

TEST_CASE("Slots a reimport adds draw the default", "[scene renderer]")
{
    Fixture fixture;

    const Entity entity = fixture.World.CreateEntity("Painted");
    entity.Emplace<MeshRendererComponent>(MeshRendererComponent{ .MeshAsset = fixture.Slots });

    const MaterialHandle defaultMaterial = fixture.Handle(engine_materials::Default(fixture.Assets.Database()));
    CHECK(fixture.DrawnMaterials() == std::vector{ defaultMaterial });

    const auto reimport = [&](std::string_view obj)
    {
        fixture.Temp.Write("slots.obj", obj);
        fixture.Temp.Write("slots.mtl", "newmtl Paint\nKd 1 0 0\nnewmtl Wood\nKd 0 1 0\n");
        REQUIRE(fixture.Assets.Reimport(fixture.Slots));
    };

    SECTION("One more slot")
    {
        reimport("mtllib slots.mtl\nv 0 0 0\nv 1 0 0\nv 0 2 0\nusemtl Paint\nf 1 2 3\nusemtl Wood\nf 1 3 2\n");
        REQUIRE(fixture.Assets.Get(fixture.Slots).MaterialSlots.size() == 2);
        CHECK(fixture.DrawnMaterials() == std::vector{ defaultMaterial, defaultMaterial });

        // The new slot's material is made by the mesh's import, to be set when it is assigned again
        CHECK(fixture.Assets.Database().Output(fixture.Slots, "Wood"));
    }

    SECTION("A renamed slot")
    {
        reimport("mtllib slots.mtl\nv 0 0 0\nv 1 0 0\nv 0 2 0\nusemtl Wood\nf 1 2 3\n");
        CHECK(fixture.DrawnMaterials() == std::vector{ defaultMaterial });
    }
}

TEST_CASE("Two views draw the shadows once and the scene each, in their own targets", "[scene renderer]")
{
    Fixture fixture;
    fixture.Subject.SetToneMapMaterial(fixture.ToneMap);
    fixture.Subject.SetOutlineMaterial(fixture.Outline);

    AddLight(fixture.World, LightType::Spot, true);
    const Entity entity = AddMesh(fixture, "Mesh");

    const SceneTargets other(fixture.Gpu, 32, 32);
    const PassInfo otherPass{ .Colors = { TextureHandle{ 52, 7 } } };
    const std::array views{ SceneViewInfo{ fixture.MainPass, &fixture.Targets, { entity, fixture.Mask } }, SceneViewInfo{ otherPass, &other } };

    fixture.Resources.Sync();
    FrameRecorder frame = fixture.Renderer.BeginRecording();
    fixture.Subject.BuildLighting(fixture.World, frame.Lighting());
    fixture.Subject.Record(frame, fixture.World, views);
    fixture.Renderer.Submit(std::move(frame));

    const auto& passes = fixture.Renderer.Submitted->GetPasses();
    REQUIRE(passes.size() == 7);

    const std::array names{ "Shadows", "Outline Mask", "Scene", "Tone Mapping", "Outline", "Scene", "Tone Mapping" };
    for (size_t i = 0; i < names.size(); ++i)
        CHECK(std::string_view(passes[i].GetInfo().Name) == names[i]);

    CHECK(passes[2].GetInfo().Colors == PassColors{ fixture.Targets.Color() });
    CHECK(passes[5].GetInfo().Colors == PassColors{ other.Color() });
    CHECK(passes[3].GetInfo().Colors == fixture.MainPass.Colors);
    CHECK(passes[6].GetInfo().Colors == otherPass.Colors);
}
