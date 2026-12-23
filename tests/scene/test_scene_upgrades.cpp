#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/scene/scene_asset.hpp>

#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

// The matrix of a transform in a version 1 file, as it was made from the angles then
static glm::mat4 MatrixOf(const glm::vec3& position, const glm::vec3& degrees, const glm::vec3& scale)
{
    return glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(glm::quat(glm::radians(degrees))) * glm::scale(glm::mat4(1.0f), scale);
}

static nlohmann::json ReadJson(const fs::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    return nlohmann::json::parse(std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()));
}

// The entities of the scene whose names are A, B and C, each under the one before, are where a version 1 file had them
static void CheckPlaces(const Scene& scene)
{
    REQUIRE(scene.GetRoots().size() == 1);

    const ConstEntity a = scene.GetEntity(scene.GetRoots()[0]);
    const ConstEntity b = scene.GetEntity(a.Get<RelationshipComponent>().Children.at(0));
    const ConstEntity c = scene.GetEntity(b.Get<RelationshipComponent>().Children.at(0));

    const glm::mat4 placeOfA = MatrixOf({ 1.0f, 2.0f, 3.0f }, { 190.0f, -45.5f, 370.0f }, { 1.0f, 1.0f, 1.0f });
    const glm::mat4 placeOfB = placeOfA * MatrixOf({ 0.1f, 0.0f, 0.0f }, { -59.753746f, 59.036243f, -3.318875e-06f }, { 2.0f, 3.0f, 0.5f });

    CHECK(a.Get<WorldTransformComponent>().Matrix == placeOfA);
    CHECK(b.Get<WorldTransformComponent>().Matrix == placeOfB);
    CHECK(c.Get<WorldTransformComponent>().Matrix == placeOfB * MatrixOf({ 0.0f, 0.0f, 0.0f }, { 12.3f, 90.0f, -45.0f }, { 1.0f, 1.0f, 1.0f }));
}

TEST_CASE("A version 1 scene has exactly the transforms it had, also once it is saved as version 2", "[scene upgrades]")
{
    // The entities have no ids, so the upgraded file is also written when it is imported
    const TempFolder temp;
    const fs::path file = temp.Write("old.scene", R"({ "version": 1, "entities": [
        { "name": "A", "position": [1, 2, 3], "rotation": [190, -45.5, 370], "children": [
            { "name": "B", "position": [0.1, 0, 0], "rotation": [-59.753746, 59.036243, -3.318875e-06], "scale": [2, 3, 0.5], "children": [
                { "name": "C", "rotation": [12.3, 90, -45] }
            ] }
        ] }
    ] })");

    {
        ProjectRuntime runtime(GetEngineResources(), temp.Path());
        AssetManager& assets = runtime.Assets();
        const SceneID id = assets.Load<SceneAsset>("old.scene");
        REQUIRE(assets.Find(id));

        Scene scene;
        scene.Open(assets.Get(id), assets, id);
        CheckPlaces(scene);

        const nlohmann::json written = ReadJson(file);
        CHECK(written.at("version") == 2);
        CHECK(written.at("entities")[0].at("rotation").size() == 4);
        CHECK(written.at("entities")[0].contains("id"));
    }

    // Read again, without the step running a second time, and then saved
    for (int start = 0; start < 2; ++start)
    {
        ProjectRuntime runtime(GetEngineResources(), temp.Path());
        AssetManager& assets = runtime.Assets();
        const SceneID id = assets.Load<SceneAsset>("old.scene");
        REQUIRE(assets.Find(id));

        Scene scene;
        scene.Open(assets.Get(id), assets, id);
        CheckPlaces(scene);
        REQUIRE(crimson::tests::SaveScene(assets, id, scene));
    }
}

TEST_CASE("A version 1 scene without rotations, or with none of an entity's, is read as it is", "[scene upgrades]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), temp.Path());

    CHECK(runtime.Assets().ParseAsset<SceneAsset>(R"({ "version": 1 })", "test"));

    const auto scene = runtime.Assets().ParseAsset<SceneAsset>(R"({ "entities": [ { "id": "00000000-0000-4000-8000-0000000000a1" } ] })", "test");
    REQUIRE(scene);

    const ConstEntity entity = scene->Entities.GetEntity(scene->Entities.GetRoots()[0]);
    CHECK(entity.Get<TransformComponent>() == TransformComponent{});
}

TEST_CASE("A broken rotation in a version 1 scene still fails it", "[scene upgrades]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), temp.Path());

    const LogCounter errors(LogLevel::Error, "Invalid document 'test'");
    int broken = 0;

    for (const std::string_view rotation : { "\"up\"", "[0, 90]", "[0, \"90\", 0]", "5" })
    {
        INFO(rotation);
        const std::string text = R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000a1", "rotation": )" + std::string(rotation) + " } ] }";
        CHECK_FALSE(runtime.Assets().ParseAsset<SceneAsset>(text, "test"));
        CHECK(errors.Count() == ++broken);
    }
}
