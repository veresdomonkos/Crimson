#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/importers/material_asset.hpp>
#include <crimson/asset_manager/importers/shader_asset.hpp>
#include <crimson/asset_manager/importers/texture_asset.hpp>

#include "support/fake_gpu.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::FakeGpuResourceManager;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

namespace
{
    constexpr std::string_view kShader = R"(
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)";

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

    // The file times can be too coarse to tell two quick saves apart, so the change is made to look later
    void Touch(const fs::path& file, std::chrono::seconds ahead = std::chrono::seconds(2))
    {
        fs::last_write_time(file, fs::last_write_time(file) + ahead);
    }

    bool Contains(const std::vector<AssetID>& ids, AssetID id)
    {
        return std::ranges::find(ids, id) != ids.end();
    }

    std::string MaterialWith(std::string_view shader, std::string_view color)
    {
        return std::string(R"({ "shader": ")") + std::string(shader) + R"(", "properties": { "Color": )" + std::string(color) + " } }";
    }
}

TEST_CASE("A material's shader and textures are loaded before it is made", "[assets]")
{
    const TempFolder temp;
    temp.Write("mine.hlsl", kShader);
    temp.Write("image.bmp", MakeImage());
    temp.Write("mine.mat", R"({ "shader": "mine.hlsl", "textures": { "ColorMap": "image.bmp" } })");

    FakeGpuResourceManager gpu;
    AssetManager assets(gpu, temp.Path());
    AssetLoader& loader = assets.Loader();

    const ShaderID shader = assets.Database().Find<ShaderAsset>("mine.hlsl");
    const TextureID texture = assets.Database().Find<TextureAsset>("image.bmp");
    const MaterialID material = assets.Database().Find<MaterialAsset>("mine.mat");

    CHECK_FALSE(loader.IsLoaded(shader));
    CHECK_FALSE(loader.IsLoaded(texture));

    REQUIRE(loader.Get(material));
    CHECK(loader.IsLoaded(shader));
    CHECK(loader.IsLoaded(texture));
}

TEST_CASE("Find gives only what is already loaded", "[assets]")
{
    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());

    FakeGpuResourceManager gpu;
    AssetManager assets(gpu, temp.Path());
    AssetLoader& loader = assets.Loader();

    const TextureID texture = assets.Database().Find<TextureAsset>("image.bmp");
    const AssetLoader& reader = loader;

    CHECK(reader.Find(texture) == nullptr);
    CHECK_FALSE(loader.IsLoaded(texture));

    const TextureHandle* loaded = loader.Get(texture);
    REQUIRE(loaded);
    CHECK(reader.Find(texture) == loaded);

    CHECK(reader.Find(TextureID{}) == nullptr);
}

TEST_CASE("A loaded material keeps the data it was made from", "[assets]")
{
    const TempFolder temp;
    temp.Write("mine.mat", MaterialWith("engine/shaders/S_Lit.hlsl", "[1, 0, 0, 1]"));

    FakeGpuResourceManager gpu;
    AssetManager assets(gpu, temp.Path());
    AssetLoader& loader = assets.Loader();

    const MaterialID material = assets.Database().Find<MaterialAsset>("mine.mat");
    REQUIRE(loader.Get(material));

    temp.Write("mine.mat", MaterialWith("engine/shaders/S_Lit.hlsl", "[0, 1, 0, 1]"));

    const MaterialData* kept = loader.GetData(material);
    REQUIRE(kept);
    CHECK(kept->Properties.at("Color") == std::vector{ 1.0f, 0.0f, 0.0f, 1.0f });

    const std::optional<MaterialData> onDisk = loader.Read(material);
    REQUIRE(onDisk);
    CHECK(onDisk->Properties.at("Color") == std::vector{ 0.0f, 1.0f, 0.0f, 1.0f });
}

TEST_CASE("A removed texture stays in its material's data as a missing reference", "[assets]")
{
    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());
    temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })");

    FakeGpuResourceManager gpu;
    AssetManager assets(gpu, temp.Path());
    AssetLoader& loader = assets.Loader();

    const TextureID texture = assets.Database().Find<TextureAsset>("image.bmp");
    const MaterialID material = assets.Database().Find<MaterialAsset>("mine.mat");
    REQUIRE(loader.Get(material));

    REQUIRE(assets.Delete(texture));

    CHECK(assets.Database().IsMissing(texture));
    CHECK(loader.IsLoaded(material));

    const MaterialData* data = loader.GetData(material);
    REQUIRE(data);
    CHECK(data->Textures.at("ColorMap") == texture);
}

TEST_CASE("Reimporting a material makes it again from its file", "[assets]")
{
    const TempFolder temp;
    temp.Write("mine.mat", MaterialWith("engine/shaders/S_Lit.hlsl", "[1, 0, 0, 1]"));

    FakeGpuResourceManager gpu;
    AssetManager assets(gpu, temp.Path());
    AssetLoader& loader = assets.Loader();

    const MaterialID material = assets.Database().Find<MaterialAsset>("mine.mat");
    REQUIRE(loader.Get(material));

    MaterialData edited = *loader.GetData(material);
    edited.Properties["Color"] = { 0.0f, 0.0f, 1.0f, 1.0f };
    REQUIRE(loader.Apply(material, edited) == AssetUpdate::Updated);

    REQUIRE(assets.Reimport(material, nlohmann::json::object()));

    // Importing again starts over from the source: keeping unsaved edits is for saving
    REQUIRE(loader.IsLoaded(material));
    CHECK(loader.GetData(material)->Properties.at("Color") == std::vector{ 1.0f, 0.0f, 0.0f, 1.0f });
}

TEST_CASE("Only assets that were loaded are checked for changes", "[assets]")
{
    const TempFolder temp;
    const fs::path shaderFile = temp.Write("mine.hlsl", kShader);
    temp.Write("mine.mat", R"({ "shader": "mine.hlsl" })");

    FakeGpuResourceManager gpu;
    AssetManager assets(gpu, temp.Path());
    AssetLoader& loader = assets.Loader();

    const ShaderID shader = assets.Database().Find<ShaderAsset>("mine.hlsl");
    const MaterialID material = assets.Database().Find<MaterialAsset>("mine.mat");

    // Never loaded, so there is nothing to load again: it gets the new version when it is first needed
    Touch(shaderFile);
    CHECK(loader.ReloadChanged().empty());
    CHECK_FALSE(loader.IsLoaded(shader));

    REQUIRE(loader.Get(material));

    Touch(shaderFile, std::chrono::seconds(4));
    const std::vector<AssetID> reloaded = loader.ReloadChanged();
    CHECK(reloaded.size() == 2);
    CHECK(Contains(reloaded, shader));
    CHECK(Contains(reloaded, material));
}
