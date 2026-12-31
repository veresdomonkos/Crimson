#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/assets/gpu/gpu_assets.hpp>
#include <crimson/editor/asset_thumbnails.hpp>
#include <crimson/editor/editor_icons.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>

#include "support/fake_gpu.hpp"
#include "support/gltf_files.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::FakeGpuResourceManager;
using crimson::tests::TempFolder;

// A 1x1 uncompressed BMP, as PNGs are hard to write out by hand
static std::string MakeImage()
{
    constexpr std::array<unsigned char, 58> kBytes = {
        'B', 'M', 58, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
        40, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0, 4, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        255, 0, 0, 0
    };
    return std::string(reinterpret_cast<const char*>(kBytes.data()), kBytes.size());
}

TEST_CASE("A texture preview shows what is stored, is made between frames, and goes with the thumbnails", "[editor][assets]")
{
    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());

    FakeGpuResourceManager gpu;
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const TextureID id = assets.Database().Find<Texture>("image.bmp");

    // Not loaded, as what the Assets panel shows is a file
    REQUIRE_FALSE(assets.Find(id));

    {
        editor::AssetThumbnails thumbnails(assets, gpu);

        CHECK_FALSE(thumbnails.Get(id));
        CHECK_FALSE(thumbnails.Failed(id));
        CHECK(gpu.LiveTextures == 0);

        thumbnails.Sync();

        const TextureHandle preview = thumbnails.Get(id);
        REQUIRE(preview);
        CHECK(gpu.LastTextureInfo.Format == TextureFormat::RGBA8);
        CHECK(gpu.LiveTextures == 1);

        // Asked for again, it is the same one
        thumbnails.Sync();
        CHECK(thumbnails.Get(id).GetRaw() == preview.GetRaw());
        CHECK(gpu.LiveTextures == 1);
    }

    CHECK(gpu.LiveTextures == 0);
}

TEST_CASE("A texture's preview is made again when its settings change, and when that is undone", "[editor][assets]")
{
    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());

    FakeGpuResourceManager gpu;
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const TextureID id = assets.Database().Find<Texture>("image.bmp");
    REQUIRE(assets.Load(id));

    editor::AssetThumbnails thumbnails(assets, gpu);
    std::ignore = thumbnails.Get(id);
    thumbnails.Sync();

    const TextureHandle before = thumbnails.Get(id);
    REQUIRE(before);

    const auto setFlip = [&](bool flip)
    {
        return assets.PatchSettings(id, [&](MutAnyPtr settings) { settings.As<TextureImporter>().FlipY = flip; });
    };

    REQUIRE(setFlip(true));
    thumbnails.Sync();

    const TextureHandle flipped = thumbnails.Get(id);
    REQUIRE(flipped);
    CHECK(flipped.GetRaw() != before.GetRaw());

    // What undoing an Apply does
    REQUIRE(setFlip(false));
    thumbnails.Sync();

    CHECK(thumbnails.Get(id).GetRaw() != flipped.GetRaw());
    CHECK(gpu.LiveTextures == 1);
}

TEST_CASE("The preview of a deleted texture goes, though it was never loaded", "[editor][assets]")
{
    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());

    FakeGpuResourceManager gpu;
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const TextureID id = assets.Database().Find<Texture>("image.bmp");

    editor::AssetThumbnails thumbnails(assets, gpu);
    std::ignore = thumbnails.Get(id);
    thumbnails.Sync();
    REQUIRE(thumbnails.Get(id));
    REQUIRE(gpu.LiveTextures == 1);

    REQUIRE(assets.Delete(id));
    thumbnails.Sync();

    CHECK(gpu.LiveTextures == 0);
}

namespace
{
    // A project with one texture that is never loaded, whose preview was made
    struct UnloadedPreview
    {
        TempFolder Temp;
        std::filesystem::path File = Temp.Write("image.bmp", MakeImage());

        FakeGpuResourceManager Gpu;
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        TextureID Id = Assets.Database().Find<Texture>("image.bmp");
        editor::AssetThumbnails Thumbnails{ Assets, Gpu };
        TextureHandle Before;

        UnloadedPreview()
        {
            std::ignore = Thumbnails.Get(Id);
            Thumbnails.Sync();

            Before = Thumbnails.Get(Id);
            REQUIRE(Before);
            REQUIRE_FALSE(Assets.Find(Id));
        }

        // The file times can be too coarse to tell two quick writes apart, so the change is made to look later
        void Rewrite(std::string_view contents)
        {
            Temp.Write("image.bmp", contents);
            std::filesystem::last_write_time(File, std::filesystem::last_write_time(File) + std::chrono::seconds(2));
        }
    };
}

TEST_CASE_METHOD(UnloadedPreview, "Applying settings to a texture that was never loaded makes its preview again", "[editor][assets]")
{
    REQUIRE(Assets.PatchSettings<TextureImporter>(Id, [](TextureImporter& settings) { settings.FlipY = true; }));
    Thumbnails.Sync();

    const TextureHandle after = Thumbnails.Get(Id);
    REQUIRE(after);
    CHECK(after.GetRaw() != Before.GetRaw());
    CHECK(Gpu.LiveTextures == 1);
    CHECK_FALSE(Assets.Find(Id));
}

TEST_CASE_METHOD(UnloadedPreview, "A texture changed on disk makes its preview again after Refresh, though it isn't loaded", "[editor][assets]")
{
    // Green instead of blue
    std::string repainted = MakeImage();
    repainted[54] = 0;
    repainted[55] = static_cast<char>(255);
    Rewrite(repainted);

    std::ignore = Assets.Refresh();
    Thumbnails.Sync();

    const TextureHandle after = Thumbnails.Get(Id);
    REQUIRE(after);
    CHECK(after.GetRaw() != Before.GetRaw());
    CHECK(Gpu.LiveTextures == 1);
}

TEST_CASE_METHOD(UnloadedPreview, "A texture whose file no longer imports keeps its last preview", "[editor][assets]")
{
    Rewrite("not an image");

    const crimson::tests::LogCounter errors(LogLevel::Error, "Failed to load image.bmp");
    std::ignore = Assets.Refresh();
    Thumbnails.Sync();

    CHECK(errors.Count() == 1);
    CHECK(Thumbnails.Get(Id).GetRaw() == Before.GetRaw());
    CHECK_FALSE(Thumbnails.Failed(Id));
}

TEST_CASE_METHOD(UnloadedPreview, "Refresh finding a texture's file gone retires its preview", "[editor][assets]")
{
    std::filesystem::remove(File);

    std::ignore = Assets.Refresh();
    Thumbnails.Sync();

    CHECK(Gpu.LiveTextures == 0);
}

TEST_CASE("An editor icon is made between frames, and a missing one is reported once", "[editor][assets]")
{
    FakeGpuResourceManager gpu;
    editor::EditorIcons icons(gpu);

    const crimson::tests::LogCounter errors(LogLevel::Error, "No embedded icon");

    CHECK_FALSE(icons.Get("icons/crimson.png"));
    CHECK_FALSE(icons.Get("icons/nothing.png"));
    CHECK(gpu.LiveTextures == 0);

    icons.Sync();

    CHECK(icons.Get("icons/crimson.png"));
    CHECK_FALSE(icons.Get("icons/nothing.png"));
    CHECK(gpu.LiveTextures == 1);
    CHECK(gpu.LastTextureInfo.MipLevels == 1);

    icons.Sync();
    CHECK(icons.Get("icons/crimson.png"));
    CHECK(errors.Count() == 1);
}

TEST_CASE("The preview of an image a model holds is made from what was imported, once it is loaded", "[editor][assets]")
{
    using namespace crimson::tests::gltf;

    const TempFolder temp;

    Model model = Triangle();
    const int texture = AddTexture(model, MakeBmp(), "Albedo");
    model.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", texture } } } } } } });
    model.Json["meshes"][0]["primitives"][0]["material"] = 0;
    temp.Write("model.glb", Glb(model));

    // Imported once, for the next run to know what it made, as it knows the images of a model it hasn't loaded yet
    {
        ProjectRuntime first(GetEngineResources(), RegisterEngineTypes, temp.Path());
        REQUIRE(first.Assets().Load(first.Assets().Database().Find<SceneAsset>("model.glb")));
    }

    FakeGpuResourceManager gpu;
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const SceneID scene = assets.Database().Find<SceneAsset>("model.glb");
    const TextureID albedo = assets.Database().As<Texture>(assets.Database().Output(scene, "Albedo"));
    REQUIRE(albedo);
    REQUIRE(assets.Database().GetInfo(albedo)->IsSubAsset());

    editor::AssetThumbnails thumbnails(assets, gpu);

    SECTION("Not loaded, there is nothing to show, and it isn't an error")
    {
        const crimson::tests::LogCounter errors(LogLevel::Error, "");

        std::ignore = thumbnails.Get(albedo);
        thumbnails.Sync();

        CHECK_FALSE(thumbnails.Get(albedo));
        CHECK(thumbnails.Failed(albedo));
        CHECK(errors.Count() == 0);
        CHECK(gpu.LiveTextures == 0);

        // And it isn't remembered as one that can't be, for it to show once it is loaded
        REQUIRE(assets.Load(albedo));
        thumbnails.Sync();

        CHECK(thumbnails.Get(albedo));
        CHECK(gpu.LiveTextures == 1);
        CHECK(gpu.LastTextureInfo.Format == TextureFormat::RGBA8);
    }

    SECTION("Loaded, it is shown as stored, whatever sRGB it was imported with")
    {
        REQUIRE(assets.Load(albedo));
        REQUIRE(assets.Get(albedo).Srgb);

        std::ignore = thumbnails.Get(albedo);
        thumbnails.Sync();

        REQUIRE(thumbnails.Get(albedo));
        CHECK(gpu.LastTextureInfo.Format == TextureFormat::RGBA8);
    }

    SECTION("When the model is imported again, the preview of its image is made again from the new one")
    {
        REQUIRE(assets.Load(albedo));
        std::ignore = thumbnails.Get(albedo);
        thumbnails.Sync();

        const TextureHandle before = thumbnails.Get(albedo);
        REQUIRE(before);
        const std::vector<std::byte> oldPixels = assets.Get(albedo).Pixels;

        // Painted over, as when it is exported again
        Model repainted = Triangle();
        const int repaintedTexture = AddTexture(repainted, MakeBmp(255, 0, 0), "Albedo");
        repainted.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", repaintedTexture } } } } } } });
        repainted.Json["meshes"][0]["primitives"][0]["material"] = 0;
        temp.Write("model.glb", Glb(repainted));

        REQUIRE(assets.Reimport(scene));
        REQUIRE(assets.Get(albedo).Pixels != oldPixels);

        thumbnails.Sync();
        CHECK(gpu.LiveTextures == 1);

        const TextureHandle after = thumbnails.Get(albedo);
        REQUIRE(after);
        CHECK(after.GetRaw() != before.GetRaw());
    }
}
