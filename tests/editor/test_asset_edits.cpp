#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <crimson/assets/material.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/shader.hpp>
#include <crimson/assets/texture.hpp>

#include <crimson/scene/entity.hpp>
#include <crimson/assets/gpu/gpu_assets.hpp>
#include <crimson/editor/asset_edits.hpp>
#include <crimson/editor/edit_history.hpp>
#include <crimson/editor/scene_edits.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/asset_loading.hpp"
#include "support/fake_gpu.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::editor::AssetEdits;
using crimson::editor::EditHistory;
using crimson::editor::SceneEdits;
using crimson::tests::FakeGpuResourceManager;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
    std::string ReadFile(const std::filesystem::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    // A 1x1 uncompressed BMP, as PNGs are hard to write out by hand
    std::string MakeImage()
    {
        constexpr std::array<unsigned char, 58> kBytes = {
            'B', 'M', 58, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
            40, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0, 4, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            255, 0, 0, 0
        };
        return std::string(reinterpret_cast<const char*>(kBytes.data()), kBytes.size());
    }

    struct Project
    {
        TempFolder Temp;
        FakeGpuResourceManager Gpu;
        std::filesystem::path File = Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "properties": { "Color": [1, 0, 0, 1] } })");
        std::filesystem::path Picture = Temp.Write("picture.bmp", MakeImage());
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        GpuAssets Resources{ Assets, Gpu };
        AssetEdits Edits{ Assets };
        EditHistory History;
        MaterialID Id = Assets.Database().Find<Material>("mine.mat");
        TextureID Image = Assets.Database().Find<Texture>("picture.bmp");

        // What is drawn and edited is loaded, as the editor does for what it shows
        Project() { LoadAll(Assets); }

        // Goes back to what the files say
        void DiscardAll()
        {
            for (const AssetID id : Assets.Unsaved())
                Assets.Revert(id);
        }

        Material MakeChanged()
        {
            Material data = *Edits.Get(Id);
            data.Properties["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f };
            return data;
        }

        [[nodiscard]] CullMode GpuCull(MaterialHandle handle) const { return Gpu.Materials.at(handle.GetRaw()).Settings.Cull; }
    };

    // What the engine draws a material that isn't there as
    MaterialHandle MissingHandle(Project& project)
    {
        return project.Resources.Get(engine_materials::Missing(project.Assets.Database()));
    }

    struct Fixture : Project
    {
        Fixture() { History.AddSource(Edits); }
    };

    // With the scene's edits too, which are collected first
    struct SceneFixture : Project
    {
        Scene World;
        SceneEdits SceneUndo{ Assets };

        SceneFixture()
        {
            SceneUndo.SetScene(World, {});
            History.AddSource(SceneUndo);
            History.AddSource(Edits);
        }
    };
}

TEST_CASE_METHOD(Fixture, "Looking at a material doesn't change anything", "[asset edits]")
{
    REQUIRE(Edits.Get(Id));

    CHECK_FALSE(Assets.IsUnsaved(Id));
    CHECK_FALSE(Assets.HasUnsaved());
}

TEST_CASE_METHOD(Fixture, "An edit is unsaved until it is saved", "[asset edits]")
{
    // Reading the material writes the guid of its shader into the file, so the file is compared against what it is after that
    const Material changed = MakeChanged();
    const std::string before = ReadFile(File);

    Edits.Set(Id, changed);

    CHECK(Assets.IsUnsaved(Id));
    CHECK(Assets.HasUnsaved());
    CHECK(*Edits.Get(Id) == changed);
    CHECK(ReadFile(File) == before);

    SECTION("Saving writes the file and clears it")
    {
        REQUIRE(Assets.Save(Id));

        CHECK_FALSE(Assets.IsUnsaved(Id));
        CHECK(ReadFile(File) != before);

        ProjectRuntime reopenedRuntime(GetEngineResources(), Temp.Path());
        AssetManager& reopened = reopenedRuntime.Assets();
        LoadAll(reopened);
        CHECK(reopened.Get(Id).Properties.at("Color") == changed.Properties.at("Color"));
    }

    SECTION("Saving everything does the same")
    {
        REQUIRE(Assets.SaveAll());
        CHECK_FALSE(Assets.HasUnsaved());
    }

    SECTION("Discarding everything goes back to the file")
    {
        DiscardAll();

        CHECK_FALSE(Assets.HasUnsaved());
        CHECK(Edits.Get(Id)->Properties.at("Color").Numbers == std::vector{ 1.0f, 0.0f, 0.0f, 1.0f });
        CHECK(ReadFile(File) == before);
    }

    SECTION("Changing it back by hand leaves the mark, as it is only a mark")
    {
        Material original = changed;
        original.Properties["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        Edits.Set(Id, original);

        // Which edits are as saved again is the history's to say, by where it was saved
        CHECK(Assets.IsUnsaved(Id));
    }

    SECTION("An asset that is gone has nothing unsaved")
    {
        REQUIRE(Assets.Delete(Id));
        Edits.Forget(Id);

        CHECK_FALSE(Assets.HasUnsaved());
    }
}

TEST_CASE_METHOD(Fixture, "Edits reach the GPU when the assets are synced", "[asset edits]")
{
    Resources.Sync();
    const MaterialHandle handle = Resources.Get(Id);
    REQUIRE(handle);

    Material changed = MakeChanged();
    changed.Settings.Cull = CullMode::None;
    Edits.Set(Id, changed);

    // Panels make the edit in the middle of a frame, when the GPU's copy has to stay as it is
    CHECK(GpuCull(handle) == CullMode::Back);

    Resources.Sync();
    CHECK(Resources.Get(Id) == handle);
    CHECK(GpuCull(handle) == CullMode::None);

    SECTION("Discarding everything shows the file's version again")
    {
        DiscardAll();
        Resources.Sync();
        CHECK(GpuCull(handle) == CullMode::Back);
    }
}

TEST_CASE_METHOD(Fixture, "Another shader gives the material a new handle", "[asset edits]")
{
    Temp.Write("own.hlsl", R"(
#include "crimson/bindings.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
    Assets.Refresh();
    LoadAll(Assets);
    Resources.Sync();

    const MaterialHandle before = Resources.Get(Id);

    Material changed = *Edits.Get(Id);
    changed.Shader = Assets.Database().Find<Shader>("own.hlsl");
    Edits.Set(Id, changed);

    Resources.Sync();
    CHECK(Resources.Get(Id) != before);

    // Not again on the next sync
    const MaterialHandle after = Resources.Get(Id);
    Resources.Sync();
    CHECK(Resources.Get(Id) == after);
}

TEST_CASE_METHOD(Fixture, "An edit that can't be shown draws as the missing material, and stays an edit", "[asset edits]")
{
    Temp.Write("broken.hlsl", "this does not compile");
    Assets.Refresh();
    LoadAll(Assets);
    Resources.Sync();

    Material changed = *Edits.Get(Id);
    changed.Shader = Assets.Database().Find<Shader>("broken.hlsl");
    Edits.Set(Id, changed);

    Resources.Sync();

    CHECK(Resources.Get(Id) == MissingHandle(*this));
    CHECK(Edits.Get(Id)->Shader == Assets.Database().Find<Shader>("broken.hlsl"));
    CHECK(Assets.IsUnsaved(Id));
    CHECK(History.Commit());

    // Undone, it works again
    REQUIRE(History.Undo());
    Resources.Sync();
    CHECK(Resources.Get(Id) != MissingHandle(*this));
}

TEST_CASE_METHOD(Fixture, "Engine materials can't be edited", "[asset edits]")
{
    const MaterialID engine = engine_materials::Default(Assets.Database());

    Material changed = *Edits.Get(engine);
    changed.Settings.Cull = CullMode::None;
    Edits.Set(engine, changed);

    CHECK_FALSE(Assets.IsUnsaved(engine));
    CHECK(Edits.Get(engine)->Settings.Cull == CullMode::Back);
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "A material property change is undone and redone", "[asset edits]")
{
    Resources.Sync();
    const MaterialHandle handle = Resources.Get(Id);
    const Material original = *Edits.Get(Id);

    Material changed = MakeChanged();
    changed.Settings.Cull = CullMode::None;
    Edits.Set(Id, changed);
    REQUIRE(History.Commit());
    Resources.Sync();

    REQUIRE(History.Undo());
    CHECK(*Edits.Get(Id) == original);

    // Undoing shows on the GPU when synced, like an edit
    CHECK(GpuCull(handle) == CullMode::None);
    Resources.Sync();
    CHECK(GpuCull(handle) == CullMode::Back);

    REQUIRE(History.Redo());
    Resources.Sync();
    CHECK(*Edits.Get(Id) == changed);
    CHECK(Assets.IsUnsaved(Id));
    CHECK(GpuCull(handle) == CullMode::None);
}

TEST_CASE_METHOD(Fixture, "A setting and a texture are undone", "[asset edits]")
{
    const Material original = *Edits.Get(Id);

    Material changed = original;
    changed.Settings.Cull = CullMode::None;
    changed.Textures["ColorMap"] = Assets.Database().Find<Texture>("picture.bmp");
    Edits.Set(Id, changed);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Edits.Get(Id)->Settings.Cull == original.Settings.Cull);
    CHECK_FALSE(Edits.Get(Id)->Textures.contains("ColorMap"));

    REQUIRE(History.Redo());
    CHECK(*Edits.Get(Id) == changed);
}

TEST_CASE_METHOD(Fixture, "Many sets before a commit are one step", "[asset edits]")
{
    const Material original = *Edits.Get(Id);

    // Like a slider being dragged
    for (const float green : { 0.2f, 0.5f, 0.8f })
    {
        Material data = original;
        data.Properties["Color"] = { 0.0f, green, 0.0f, 1.0f };
        Edits.Set(Id, data);
    }

    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(*Edits.Get(Id) == original);
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Fixture, "Setting it back before the step ends is no step", "[asset edits]")
{
    const Material original = *Edits.Get(Id);

    Edits.Set(Id, MakeChanged());
    Edits.Set(Id, original);

    CHECK_FALSE(History.Commit());
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Fixture, "Saving clears the mark, and undoing past a save sets it again", "[asset edits]")
{
    Edits.Set(Id, MakeChanged());
    REQUIRE(History.Commit());
    REQUIRE(Assets.Save(Id));
    CHECK_FALSE(Assets.IsUnsaved(Id));

    // Undoing past it is an edit of the saved material
    REQUIRE(History.Undo());
    CHECK(Assets.IsUnsaved(Id));
}

TEST_CASE_METHOD(Fixture, "A shader change is undone through the sync and asks for handles again", "[asset edits]")
{
    Temp.Write("own.hlsl", R"(
#include "crimson/bindings.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
    Assets.Refresh();
    LoadAll(Assets);

    Resources.Sync();
    const MaterialHandle before = Resources.Get(Id);

    Material changed = *Edits.Get(Id);
    changed.Shader = Assets.Database().Find<Shader>("own.hlsl");
    Edits.Set(Id, changed);
    REQUIRE(History.Commit());
    Resources.Sync();
    CHECK(Resources.Get(Id) != before);

    REQUIRE(History.Undo());
    Resources.Sync();
    CHECK(Assets.Get(Id).Shader == Assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl"));
    CHECK(Gpu.Materials.at(Resources.Get(Id).GetRaw()).Shader == Resources.Get(Assets.Get(Id).Shader));
}

TEST_CASE_METHOD(Fixture, "A step for a forgotten material is skipped", "[asset edits]")
{
    Edits.Set(Id, MakeChanged());
    REQUIRE(History.Commit());

    REQUIRE(Assets.Delete(Id));
    Edits.Forget(Id);

    CHECK(History.Undo());
    CHECK_FALSE(Assets.HasUnsaved());
    CHECK(History.Redo());
    CHECK_FALSE(Assets.HasUnsaved());
}

TEST_CASE_METHOD(Fixture, "Clearing the history keeps unsaved edits", "[asset edits]")
{
    Edits.Set(Id, MakeChanged());

    SECTION("Of a step")
    {
        REQUIRE(History.Commit());
        History.Clear();

        CHECK(Assets.IsUnsaved(Id));
        CHECK_FALSE(History.CanUndo());
    }

    SECTION("Of one that wasn't ended yet")
    {
        History.Clear();

        CHECK(Assets.IsUnsaved(Id));
        CHECK_FALSE(History.Commit());
    }
}

TEST_CASE_METHOD(SceneFixture, "Scene and material edits undo in the order they were made", "[asset edits]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    const auto x = [&] { return lamp.Get<TransformComponent>().Position.x; };

    // The lamp is what the steps change, not one of them
    History.Clear();

    const Material original = *Edits.Get(Id);
    const Material changed = MakeChanged();

    const auto move = [&](float to)
    {
        lamp.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(to, 0.0f, 0.0f); });
        REQUIRE(History.Commit());
    };

    move(1.0f);

    Edits.Set(Id, changed);
    REQUIRE(History.Commit());

    move(2.0f);

    REQUIRE(History.Undo());
    CHECK(x() == 1.0f);
    CHECK(*Edits.Get(Id) == changed);

    REQUIRE(History.Undo());
    CHECK(x() == 1.0f);
    CHECK(*Edits.Get(Id) == original);

    REQUIRE(History.Undo());
    CHECK(x() == 0.0f);
    CHECK(*Edits.Get(Id) == original);

    REQUIRE(History.Redo());
    CHECK(x() == 1.0f);
    CHECK(*Edits.Get(Id) == original);

    REQUIRE(History.Redo());
    CHECK(x() == 1.0f);
    CHECK(*Edits.Get(Id) == changed);

    REQUIRE(History.Redo());
    CHECK(x() == 2.0f);
    CHECK(*Edits.Get(Id) == changed);
}

TEST_CASE_METHOD(Fixture, "A texture's import settings are an edit of what is stored for it, which copies no pixels", "[asset edits]")
{
    const std::byte* pixels = Assets.Get(Image).Pixels.data();
    const TextureImporter original = *Assets.ImportSettings<TextureImporter>(Image);

    TextureImporter changed = original;
    changed.Srgb = !original.Srgb;
    changed.GenerateMips = !original.GenerateMips;

    Edits.Set(AssetID(Image), &changed);
    REQUIRE(History.Commit());

    CHECK(*Assets.ImportSettings<TextureImporter>(Image) == changed);
    CHECK(Assets.IsUnsaved(Image));
    CHECK(Assets.Get(Image).Pixels.data() == pixels);

    REQUIRE(History.Undo());
    CHECK(*Assets.ImportSettings<TextureImporter>(Image) == original);
    CHECK(Assets.Get(Image).Pixels.data() == pixels);

    REQUIRE(History.Redo());
    CHECK(*Assets.ImportSettings<TextureImporter>(Image) == changed);
    CHECK(Assets.Get(Image).Pixels.data() == pixels);
}

TEST_CASE_METHOD(Fixture, "A document equal to the asset's is no step", "[asset edits]")
{
    Edits.Set(AssetID(Image), Assets.ImportSettings<TextureImporter>(Image));

    CHECK_FALSE(Assets.IsUnsaved(Image));
    CHECK_FALSE(History.Commit());

    Material same = *Edits.Get(Id);
    Edits.Set(Id, same);

    CHECK_FALSE(Assets.IsUnsaved(Id));
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "A value of another type than the asset's is no edit", "[asset edits]")
{
    const LogCounter errors(LogLevel::Error, "was given for an asset of type");

    // A texture's settings aren't a material
    const Material material = *Edits.Get(Id);
    Edits.Set(AssetID(Image), &material);

    CHECK(errors.Count() == 1);
    CHECK_FALSE(Assets.IsUnsaved(Image));
    CHECK_FALSE(History.Commit());
}
