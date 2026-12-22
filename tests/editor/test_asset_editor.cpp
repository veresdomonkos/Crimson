#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/shader.hpp>
#include <crimson/assets/texture.hpp>

#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/gpu/gpu_assets.hpp>
#include <crimson/editor/asset_editor.hpp>
#include <crimson/editor/edit_history.hpp>
#include <crimson/editor/scene_editor.hpp>
#include <crimson/editor/selection.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/asset_loading.hpp"
#include "support/fake_gpu.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::editor::AssetEditor;
using crimson::editor::EditHistory;
using crimson::editor::SceneEditor;
using crimson::editor::Selection;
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
        std::filesystem::path File = Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "vectors": { "Color": [1, 0, 0, 1] } })");
        std::filesystem::path Picture = Temp.Write("picture.bmp", MakeImage());
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        GpuAssets Resources{ Assets, Gpu };
        EditHistory History;
        std::vector<AssetID> Removed;
        std::vector<AssetID> Reimported;

        // As the session does with what is gone and what is as its file says again
        AssetEditor Editor{ Assets, History,
            [this](std::span<const AssetID> ids)
            {
                Removed.assign(ids.begin(), ids.end());
                for (const AssetID id : ids)
                    History.Forget(id);
            },
            [this](std::span<const AssetID> ids)
            {
                Reimported.assign(ids.begin(), ids.end());
                for (const AssetID id : ids)
                    History.MarkSaved(id);
            } };
        MaterialID Id = Assets.Database().Find<Material>("mine.mat");
        TextureID Image = Assets.Database().Find<Texture>("picture.bmp");

        // What is drawn and edited is loaded, as the editor does for what it shows
        Project() { LoadAll(Assets); }

        // Goes back to what the files say
        void DiscardAll()
        {
            History.Commit();

            for (const AssetID id : History.Unsaved())
            {
                Assets.Revert(id);
                History.MarkSaved(id);
            }
        }

        // What saving an asset is to the history
        bool Save(AssetID id)
        {
            History.Commit();
            if (!Assets.Save(id))
                return false;

            History.MarkSaved(id);
            return true;
        }

        Material MakeChanged()
        {
            Material data = *Assets.Find(Id);
            data.Vectors["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f };
            return data;
        }

        [[nodiscard]] CullMode GpuCull(MaterialHandle handle) const { return Gpu.Materials.at(handle.GetRaw()).Settings.Cull; }
    };

    // What the engine draws a material that isn't there as
    MaterialHandle MissingHandle(Project& project)
    {
        return project.Resources.Get(engine_materials::Missing(project.Assets.Database()));
    }

    using Fixture = Project;

    // With a scene too, whose edits are in the same history
    struct SceneFixture : Project
    {
        Scene World;
        Selection Selected;
        SceneEditor SceneEdits{ World, History, Assets, Selected };
    };
}

TEST_CASE_METHOD(Fixture, "Looking at a material doesn't change anything", "[asset editor]")
{
    REQUIRE(Assets.Find(Id));

    CHECK_FALSE(History.IsUnsaved(Id));
    CHECK_FALSE(History.HasUnsaved());
}

TEST_CASE_METHOD(Fixture, "An edit is unsaved until it is saved", "[asset editor]")
{
    // Reading the material writes the guid of its shader into the file, so the file is compared against what it is after that
    const Material changed = MakeChanged();
    const std::string before = ReadFile(File);

    Editor.Edit(Id, [&](Material& asset) { asset = changed; });

    CHECK(History.IsUnsaved(Id));
    CHECK(History.HasUnsaved());
    CHECK(*Assets.Find(Id) == changed);
    CHECK(ReadFile(File) == before);

    SECTION("Saving writes the file and clears it")
    {
        REQUIRE(Save(Id));

        CHECK_FALSE(History.IsUnsaved(Id));
        CHECK(ReadFile(File) != before);

        ProjectRuntime reopenedRuntime(GetEngineResources(), Temp.Path());
        AssetManager& reopened = reopenedRuntime.Assets();
        LoadAll(reopened);
        CHECK(reopened.Get(Id).Vectors.at("Color") == changed.Vectors.at("Color"));
    }

    SECTION("Discarding everything goes back to the file")
    {
        DiscardAll();

        CHECK_FALSE(History.HasUnsaved());
        CHECK(Assets.Find(Id)->Vectors.at("Color") == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
        CHECK(ReadFile(File) == before);
    }

    SECTION("Changing it back before the step ends leaves nothing unsaved")
    {
        Material original = changed;
        original.Vectors["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        Editor.Edit(Id, [&](Material& asset) { asset = original; });

        CHECK_FALSE(History.Commit());
        CHECK_FALSE(History.IsUnsaved(Id));
    }

    SECTION("An asset that is gone has nothing unsaved")
    {
        REQUIRE(Editor.Delete(Id));

        CHECK_FALSE(History.HasUnsaved());
    }
}

TEST_CASE_METHOD(Fixture, "Edits reach the GPU when the assets are synced", "[asset editor]")
{
    Resources.Sync();
    const MaterialHandle handle = Resources.Get(Id);
    REQUIRE(handle);

    Material changed = MakeChanged();
    changed.Cull = CullMode::None;
    Editor.Edit(Id, [&](Material& asset) { asset = changed; });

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

TEST_CASE_METHOD(Fixture, "Another shader gives the material a new handle", "[asset editor]")
{
    Temp.Write("own.hlsl", R"(
#include "crimson/bindings.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
    Editor.Refresh();
    LoadAll(Assets);
    Resources.Sync();

    const MaterialHandle before = Resources.Get(Id);

    Material changed = *Assets.Find(Id);
    changed.Shader = Assets.Database().Find<Shader>("own.hlsl");
    Editor.Edit(Id, [&](Material& asset) { asset = changed; });

    Resources.Sync();
    CHECK(Resources.Get(Id) != before);

    // Not again on the next sync
    const MaterialHandle after = Resources.Get(Id);
    Resources.Sync();
    CHECK(Resources.Get(Id) == after);
}

TEST_CASE_METHOD(Fixture, "An edit that can't be shown draws as the missing material, and stays an edit", "[asset editor]")
{
    Temp.Write("broken.hlsl", "this does not compile");
    Editor.Refresh();
    LoadAll(Assets);
    Resources.Sync();

    Material changed = *Assets.Find(Id);
    changed.Shader = Assets.Database().Find<Shader>("broken.hlsl");
    Editor.Edit(Id, [&](Material& asset) { asset = changed; });

    Resources.Sync();

    CHECK(Resources.Get(Id) == MissingHandle(*this));
    CHECK(Assets.Find(Id)->Shader == Assets.Database().Find<Shader>("broken.hlsl"));
    CHECK(History.IsUnsaved(Id));
    CHECK(History.Commit());

    // Undone, it works again
    REQUIRE(History.Undo());
    Resources.Sync();
    CHECK(Resources.Get(Id) != MissingHandle(*this));
}

TEST_CASE_METHOD(Fixture, "Engine materials can't be edited", "[asset editor]")
{
    const MaterialID engine = engine_materials::Default(Assets.Database());

    Material changed = *Assets.Find(engine);
    changed.Cull = CullMode::None;
    Editor.Edit(engine, [&](Material& asset) { asset = changed; });

    CHECK_FALSE(History.IsUnsaved(engine));
    CHECK(Assets.Find(engine)->Cull == CullMode::Back);
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "A material property change is undone and redone", "[asset editor]")
{
    Resources.Sync();
    const MaterialHandle handle = Resources.Get(Id);
    const Material original = *Assets.Find(Id);

    Material changed = MakeChanged();
    changed.Cull = CullMode::None;
    Editor.Edit(Id, [&](Material& asset) { asset = changed; });
    REQUIRE(History.Commit());
    Resources.Sync();

    REQUIRE(History.Undo());
    CHECK(*Assets.Find(Id) == original);

    // Undoing shows on the GPU when synced, like an edit
    CHECK(GpuCull(handle) == CullMode::None);
    Resources.Sync();
    CHECK(GpuCull(handle) == CullMode::Back);

    REQUIRE(History.Redo());
    Resources.Sync();
    CHECK(*Assets.Find(Id) == changed);
    CHECK(History.IsUnsaved(Id));
    CHECK(GpuCull(handle) == CullMode::None);
}

TEST_CASE_METHOD(Fixture, "A setting and a texture are undone", "[asset editor]")
{
    const Material original = *Assets.Find(Id);

    Material changed = original;
    changed.Cull = CullMode::None;
    changed.Textures["ColorMap"] = Assets.Database().Find<Texture>("picture.bmp");
    Editor.Edit(Id, [&](Material& asset) { asset = changed; });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Assets.Find(Id)->Cull == original.Cull);
    CHECK_FALSE(Assets.Find(Id)->Textures.contains("ColorMap"));

    REQUIRE(History.Redo());
    CHECK(*Assets.Find(Id) == changed);
}

TEST_CASE_METHOD(Fixture, "Many sets before a commit are one step", "[asset editor]")
{
    const Material original = *Assets.Find(Id);

    // Like a slider being dragged
    for (const float green : { 0.2f, 0.5f, 0.8f })
    {
        Material data = original;
        data.Vectors["Color"] = { 0.0f, green, 0.0f, 1.0f };
        Editor.Edit(Id, [&](Material& asset) { asset = data; });
    }

    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(*Assets.Find(Id) == original);
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Fixture, "Setting it back before the step ends is no step", "[asset editor]")
{
    const Material original = *Assets.Find(Id);

    Editor.Edit(Id, [&](Material& asset) { asset = MakeChanged(); });
    Editor.Edit(Id, [&](Material& asset) { asset = original; });

    CHECK_FALSE(History.Commit());
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Fixture, "Saving clears the mark, and undoing past a save sets it again", "[asset editor]")
{
    Editor.Edit(Id, [&](Material& asset) { asset = MakeChanged(); });
    REQUIRE(History.Commit());
    REQUIRE(Save(Id));
    CHECK_FALSE(History.IsUnsaved(Id));

    // Undoing past it is an edit of the saved material
    REQUIRE(History.Undo());
    CHECK(History.IsUnsaved(Id));
}

TEST_CASE_METHOD(Fixture, "A shader change is undone through the sync and asks for handles again", "[asset editor]")
{
    Temp.Write("own.hlsl", R"(
#include "crimson/bindings.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
    Editor.Refresh();
    LoadAll(Assets);

    Resources.Sync();
    const MaterialHandle before = Resources.Get(Id);

    Material changed = *Assets.Find(Id);
    changed.Shader = Assets.Database().Find<Shader>("own.hlsl");
    Editor.Edit(Id, [&](Material& asset) { asset = changed; });
    REQUIRE(History.Commit());
    Resources.Sync();
    CHECK(Resources.Get(Id) != before);

    REQUIRE(History.Undo());
    Resources.Sync();
    CHECK(Assets.Get(Id).Shader == Assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl"));
    CHECK(Gpu.Materials.at(Resources.Get(Id).GetRaw()).Shader == Resources.Get(Assets.Get(Id).Shader));
}

TEST_CASE_METHOD(Fixture, "A step for a forgotten material is skipped", "[asset editor]")
{
    Editor.Edit(Id, [&](Material& asset) { asset = MakeChanged(); });
    REQUIRE(History.Commit());

    REQUIRE(Editor.Delete(Id));

    CHECK(History.Undo());
    CHECK_FALSE(History.HasUnsaved());
    CHECK(History.Redo());
    CHECK_FALSE(History.HasUnsaved());
}

TEST_CASE_METHOD(Fixture, "Clearing the history keeps unsaved edits", "[asset editor]")
{
    Editor.Edit(Id, [&](Material& asset) { asset = MakeChanged(); });

    SECTION("Of a step")
    {
        REQUIRE(History.Commit());
        History.Clear();

        CHECK(History.IsUnsaved(Id));
        CHECK_FALSE(History.CanUndo());
    }

    SECTION("Of one that wasn't ended yet")
    {
        History.Clear();

        CHECK(History.IsUnsaved(Id));
        CHECK_FALSE(History.Commit());
    }
}

TEST_CASE_METHOD(SceneFixture, "Scene and material edits undo in the order they were made", "[asset editor]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    const auto x = [&] { return lamp.Get<TransformComponent>().Position.x; };

    const Material original = *Assets.Find(Id);
    const Material changed = MakeChanged();

    const auto move = [&](float to)
    {
        SceneEdits.Edit<TransformComponent>(lamp, [&](TransformComponent& c) { c.Position = glm::vec3(to, 0.0f, 0.0f); });
        REQUIRE(History.Commit());
    };

    move(1.0f);

    Editor.Edit(Id, [&](Material& asset) { asset = changed; });
    REQUIRE(History.Commit());

    move(2.0f);

    REQUIRE(History.Undo());
    CHECK(x() == 1.0f);
    CHECK(*Assets.Find(Id) == changed);

    REQUIRE(History.Undo());
    CHECK(x() == 1.0f);
    CHECK(*Assets.Find(Id) == original);

    REQUIRE(History.Undo());
    CHECK(x() == 0.0f);
    CHECK(*Assets.Find(Id) == original);

    REQUIRE(History.Redo());
    CHECK(x() == 1.0f);
    CHECK(*Assets.Find(Id) == original);

    REQUIRE(History.Redo());
    CHECK(x() == 1.0f);
    CHECK(*Assets.Find(Id) == changed);

    REQUIRE(History.Redo());
    CHECK(x() == 2.0f);
    CHECK(*Assets.Find(Id) == changed);
}

TEST_CASE_METHOD(Fixture, "Applying a texture's import settings is a step that undo applies back", "[asset editor]")
{
    const TextureImporter original = *Assets.FindSettings<TextureImporter>(Image);

    TextureImporter changed = original;
    changed.Srgb = !original.Srgb;
    changed.GenerateMips = !original.GenerateMips;

    REQUIRE(Editor.EditSettings(Image, [&](MutAnyPtr settings) { settings.As<TextureImporter>() = changed; }));
    REQUIRE(History.Commit());

    // Applied, so nothing is left to save, and no document is unsaved by the step
    CHECK(*Assets.FindSettings<TextureImporter>(Image) == changed);
    CHECK_FALSE(History.IsUnsaved(Image));
    CHECK_FALSE(History.IsUnsaved(Image));

    REQUIRE(History.Undo());
    CHECK(*Assets.FindSettings<TextureImporter>(Image) == original);

    REQUIRE(History.Redo());
    CHECK(*Assets.FindSettings<TextureImporter>(Image) == changed);
}

TEST_CASE_METHOD(Fixture, "A step for import settings is skipped when another importer reads the source now", "[asset editor]")
{
    const AssetID id = Image;
    REQUIRE(Editor.EditSettings(Image, [](MutAnyPtr settings) { settings.As<TextureImporter>().Srgb = !settings.As<TextureImporter>().Srgb; }));
    REQUIRE(History.Commit());

    // The meta gets the name of a model while neither file is there, and the model comes after the project has seen that
    std::filesystem::remove(Picture);
    std::filesystem::rename(Temp.Path() / "picture.bmp.meta", Temp.Path() / "picture.obj.meta");
    Editor.Refresh();
    REQUIRE_FALSE(Assets.Database().GetInfo(id));

    Temp.Write("picture.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    Editor.Refresh();
    REQUIRE(Assets.FindSettings<ObjImporter>(id));

    const ObjImporter settings = *Assets.FindSettings<ObjImporter>(id);

    CHECK(History.Undo());
    CHECK(*Assets.FindSettings<ObjImporter>(id) == settings);
    CHECK(History.Redo());
    CHECK(*Assets.FindSettings<ObjImporter>(id) == settings);
}

TEST_CASE_METHOD(Fixture, "A patch that leaves the value as it was is no step", "[asset editor]")
{
    REQUIRE(Editor.EditSettings(Image, [](MutAnyPtr) {}));

    CHECK_FALSE(History.IsUnsaved(Image));
    CHECK_FALSE(History.Commit());

    Material same = *Assets.Find(Id);
    Editor.Edit(Id, [&](Material& asset) { asset = same; });

    CHECK_FALSE(History.Commit());
    CHECK_FALSE(History.IsUnsaved(Id));
}

TEST_CASE_METHOD(Fixture, "An asset that can't be patched is no step", "[asset editor]")
{
    // An imported texture is made again from its file, so only its settings are patched, and a material isn't a source
    CHECK_FALSE(Editor.CanEdit(Image));
    CHECK_FALSE(Editor.Edit(AssetID(Image), [](MutAnyPtr) {}));
    CHECK_FALSE(Editor.EditSettings(Id, [](MutAnyPtr) {}));

    CHECK_FALSE(History.IsUnsaved(Image));
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "A scene isn't edited as an asset, as it can't be copied for undo to keep what it was", "[asset editor]")
{
    constexpr auto editable = []<typename T>(T*) { return requires(AssetEditor& editor, TypedAssetID<T> id) { editor.Edit(id, [](T&) {}); }; };
    STATIC_REQUIRE(editable(static_cast<Material*>(nullptr)));
    STATIC_REQUIRE_FALSE(editable(static_cast<SceneAsset*>(nullptr)));

    const std::optional<SceneAsset> created = scene_files::New(Assets);
    REQUIRE(created);
    const SceneID level = Assets.Create<SceneAsset>("level.scene", *created);

    CHECK_FALSE(Editor.CanEdit(level));
    CHECK_FALSE(Editor.Edit(AssetID(level), [](MutAnyPtr) {}));
}

TEST_CASE_METHOD(Fixture, "Undoing and redoing records nothing", "[asset editor]")
{
    const Material changed = MakeChanged();
    Editor.Edit(Id, [&](Material& asset) { asset = changed; });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK_FALSE(History.Commit());

    REQUIRE(History.Redo());
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "Saving through the scene's path records no step", "[asset editor]")
{
    // The save is not an edit, so nothing is left for the history
    const std::optional<SceneAsset> created = scene_files::New(Assets);
    REQUIRE(created);

    const SceneID level = Assets.Create<SceneAsset>("level.scene", *created);
    REQUIRE(level);

    REQUIRE(Assets.Save(level, SceneAsset{}));
    CHECK_FALSE(History.IsUnsaved(level));
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "Many patches of one asset in a step are one change from where it started", "[asset editor]")
{
    const Material original = *Assets.Find(Id);

    for (const float green : { 0.2f, 0.5f, 0.8f })
        Editor.Edit(Id, [&](Material& asset) { asset.Vectors["Color"] = { 0.0f, green, 0.0f, 1.0f }; });

    REQUIRE(History.Commit());
    REQUIRE(History.Undo());
    CHECK(*Assets.Find(Id) == original);
    CHECK_FALSE(History.Undo());
}

TEST_CASE_METHOD(Fixture, "A patch that is changed back in the same step is no step", "[asset editor]")
{
    const Material original = *Assets.Find(Id);
    const Material changed = MakeChanged();

    Editor.Edit(Id, [&](Material& asset) { asset = changed; });
    Editor.Edit(Id, [&](Material& asset) { asset = original; });

    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "What is done to files tells which assets went, and which are as their file says", "[asset editor]")
{
    REQUIRE(Editor.Edit(Id, [&](Material& asset) { asset = MakeChanged(); }));
    REQUIRE(History.IsUnsaved(Id));

    SECTION("Deleting")
    {
        REQUIRE(Editor.Delete(Id));
        CHECK(Removed == std::vector{ AssetID(Id) });
        CHECK_FALSE(History.HasUnsaved());

        // Again there is nothing to delete, nor to tell
        Removed.clear();
        CHECK_FALSE(Editor.Delete(Id));
        CHECK(Removed.empty());
    }

    SECTION("A file that is gone when the folder is looked at again")
    {
        std::filesystem::remove(File);
        Editor.Refresh();
        CHECK(std::ranges::find(Removed, AssetID(Id)) != Removed.end());
        CHECK_FALSE(History.HasUnsaved());
    }

    SECTION("Importing it again gives up the edit, which undo has back")
    {
        REQUIRE(Editor.Reimport(Id));
        CHECK(Reimported == std::vector{ AssetID(Id) });
        CHECK_FALSE(History.IsUnsaved(Id));
        CHECK(Assets.Get(Id).Vectors.at("Color") == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
        CHECK(History.CanUndo());
    }

    SECTION("One that can't be imported keeps the edit")
    {
        const LogCounter errors(LogLevel::Error, "mine.mat");
        Temp.Write("mine.mat", "{ not json");

        CHECK_FALSE(Editor.Reimport(Id));
        CHECK(Reimported.empty());
        CHECK(History.IsUnsaved(Id));
        CHECK(*Assets.Find(Id) == MakeChanged());
    }
}

TEST_CASE_METHOD(Fixture, "Settings that were written but didn't import can be undone", "[asset editor]")
{
    const TextureImporter original = *Assets.FindSettings<TextureImporter>(Image);
    const std::string picture = ReadFile(Picture);
    Temp.Write("picture.bmp", "not a picture");

    const LogCounter errors(LogLevel::Error, "picture.bmp");
    CHECK_FALSE(Editor.EditSettings(Image, [](MutAnyPtr settings) { settings.As<TextureImporter>().Srgb = !settings.As<TextureImporter>().Srgb; }));
    REQUIRE(Assets.FindSettings<TextureImporter>(Image)->Srgb != original.Srgb);
    REQUIRE(History.Commit());

    Temp.Write("picture.bmp", picture);
    REQUIRE(History.Undo());
    CHECK(*Assets.FindSettings<TextureImporter>(Image) == original);
    CHECK(Assets.Find(Image));
}

namespace
{
    template <typename T>
    concept WritesAssets = requires(T& assets, AssetID id) { assets.Patch(id, [](MutAnyPtr) {}); } ||
        requires(T& assets, AssetID id) { assets.PatchSettings(id, [](MutAnyPtr) {}); } ||
        requires(T& assets, AssetID id) { assets.Save(id); } || requires(T& assets, AssetID id) { assets.Load(id); } ||
        requires(T& assets, AssetID id) { assets.Rename(id, ""); } || requires(T& assets, AssetID id) { assets.Delete(id); };
}

TEST_CASE("A manager that is only read can't be written to", "[asset editor]")
{
    STATIC_REQUIRE(WritesAssets<AssetManager>);
    STATIC_REQUIRE_FALSE(WritesAssets<const AssetManager>);
}
