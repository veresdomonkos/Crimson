#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/project/project_runtime.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/asset_manager/assets/texture.hpp>
#include <crimson/gpu_assets/gpu_assets.hpp>
#include <crimson_editor/asset_thumbnails.hpp>

#include "support/engine_resources.hpp"
#include "support/fake_gpu.hpp"
#include "support/gltf_files.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::editor::CreateTexturePreview;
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

TEST_CASE("A texture preview shows what is stored, and belongs to the caller", "[editor][assets]")
{
    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());

    FakeGpuResourceManager gpu;
    ProjectRuntime assetsRuntime(tests::GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const TextureID id = assets.Database().Find<Texture>("image.bmp");

    REQUIRE(assets.Load(id));

    GpuAssets gpuAssets(assets, gpu);
    gpuAssets.Sync();
    REQUIRE(gpuAssets.Get(id));

    const int before = gpu.LiveTextures;

    const TextureHandle preview = CreateTexturePreview(gpu, assets, id);
    REQUIRE(preview);
    CHECK(gpu.LastTextureInfo.Format == TextureFormat::RGBA8);
    CHECK(gpu.LiveTextures == before + 1);

    gpu.DestroyTexture(preview);
    CHECK(gpu.LiveTextures == before);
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
        ProjectRuntime first(tests::GetEngineResources(), temp.Path());
        REQUIRE(first.Assets().Load(first.Assets().Database().Find<Scene>("model.glb")));
    }

    FakeGpuResourceManager gpu;
    ProjectRuntime assetsRuntime(tests::GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const SceneID scene = assets.Database().Find<Scene>("model.glb");
    const TextureID albedo = assets.Database().As<Texture>(assets.Database().Output(scene, "Albedo"));
    REQUIRE(albedo);
    REQUIRE(assets.Database().GetInfo(albedo)->IsSubAsset());

    editor::AssetThumbnails thumbnails(assets, gpu);

    SECTION("Not loaded, there is nothing to show, and it isn't an error")
    {
        const crimson::tests::LogCounter errors(LogLevel::Error, "");

        CHECK_FALSE(CreateTexturePreview(gpu, assets, albedo));
        CHECK_FALSE(thumbnails.Get(albedo));
        CHECK(errors.Count() == 0);
        CHECK(gpu.LiveTextures == 0);

        // And it isn't remembered as one that can't be, for it to show once it is loaded
        REQUIRE(assets.Load(albedo));
        CHECK(thumbnails.Get(albedo));
        CHECK(gpu.LiveTextures == 1);
        CHECK(gpu.LastTextureInfo.Format == TextureFormat::RGBA8);
    }

    SECTION("Loaded, it is shown as stored, whatever sRGB it was imported with")
    {
        REQUIRE(assets.Load(albedo));
        REQUIRE(assets.Get(albedo).Srgb);

        const TextureHandle preview = CreateTexturePreview(gpu, assets, albedo);
        REQUIRE(preview);
        CHECK(gpu.LastTextureInfo.Format == TextureFormat::RGBA8);

        gpu.DestroyTexture(preview);
        CHECK(gpu.LiveTextures == 0);
    }

    SECTION("When the model is imported again, the preview of its image is made again from the new one")
    {
        REQUIRE(assets.Load(albedo));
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

        thumbnails.Release(scene);
        CHECK(gpu.LiveTextures == 0);

        const TextureHandle after = thumbnails.Get(albedo);
        REQUIRE(after);
        CHECK(after.GetRaw() != before.GetRaw());
        CHECK(gpu.LiveTextures == 1);
    }
}
