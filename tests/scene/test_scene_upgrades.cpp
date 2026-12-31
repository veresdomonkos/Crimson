#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_camera.hpp>
#include <crimson/scene/scene_instances.hpp>

#include "support/gltf_files.hpp"
#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;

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
    REQUIRE(UnderRoot(scene).size() == 1);

    const ConstEntity a = scene.GetEntity(UnderRoot(scene)[0]);
    const ConstEntity b = scene.GetEntity(a.Get<RelationshipComponent>().Children.at(0));
    const ConstEntity c = scene.GetEntity(b.Get<RelationshipComponent>().Children.at(0));

    const glm::mat4 placeOfA = MatrixOf({ 1.0f, 2.0f, 3.0f }, { 190.0f, -45.5f, 370.0f }, { 1.0f, 1.0f, 1.0f });
    const glm::mat4 placeOfB = placeOfA * MatrixOf({ 0.1f, 0.0f, 0.0f }, { -59.753746f, 59.036243f, -3.318875e-06f }, { 2.0f, 3.0f, 0.5f });

    CHECK(a.Get<WorldTransformComponent>().Matrix == placeOfA);
    CHECK(b.Get<WorldTransformComponent>().Matrix == placeOfB);
    CHECK(c.Get<WorldTransformComponent>().Matrix == placeOfB * MatrixOf({ 0.0f, 0.0f, 0.0f }, { 12.3f, 90.0f, -45.0f }, { 1.0f, 1.0f, 1.0f }));
}

TEST_CASE("A version 1 scene has exactly the transforms it had, also once it is saved as it is now", "[scene upgrades]")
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
        ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
        AssetManager& assets = runtime.Assets();
        const SceneID id = assets.Load<SceneAsset>("old.scene");
        REQUIRE(assets.Find(id));

        Scene scene;
        scene.Open(assets.Get(id), assets, id);
        CheckPlaces(scene);

        const nlohmann::json written = ReadJson(file);
        CHECK(written.at("version") == 3);
        CHECK(written.at("root").at("children")[0].at("rotation").size() == 4);
        CHECK(written.at("root").at("children")[0].contains("id"));
    }

    // Read again, without the step running a second time, and then saved
    for (int start = 0; start < 2; ++start)
    {
        ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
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
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());

    CHECK(runtime.Assets().ParseAsset<SceneAsset>(R"({ "version": 1 })", "test"));

    const auto scene = runtime.Assets().ParseAsset<SceneAsset>(R"({ "entities": [ { "id": "00000000-0000-4000-8000-0000000000a1" } ] })", "test");
    REQUIRE(scene);

    const ConstEntity entity = scene->Entities.GetEntity(UnderRoot(scene->Entities)[0]);
    CHECK(entity.Get<TransformComponent>() == TransformComponent{});
}

TEST_CASE("A broken rotation in a version 1 scene still fails it", "[scene upgrades]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());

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

namespace
{
    // An entity as an old file or a model has it
    struct OldEntity
    {
        std::string Name;
        std::string Id;
        glm::vec3 Position{ 0.0f };
        glm::quat Rotation = glm::identity<glm::quat>();
        glm::vec3 Scale{ 1.0f };
        bool Active = true;
        std::optional<glm::vec3> Degrees;   // the rotation of a version 1 file
        std::optional<glm::mat4> OfModel;   // the matrix of a model's node
        std::string Instance;
        std::string More;                   // other keys
        std::vector<OldEntity> Children;

        [[nodiscard]] glm::mat4 Local() const
        {
            if (Degrees)
                return MatrixOf(Position, *Degrees, Scale);

            TransformComponent transform{ Position, Rotation, Scale };

            // An import takes the node's matrix apart
            if (OfModel)
                transform.SetFromMatrix(*OfModel);

            return glm::translate(glm::mat4(1.0f), transform.Position) * glm::mat4_cast(transform.Rotation) * glm::scale(glm::mat4(1.0f), transform.Scale);
        }
    };

    struct OldScene
    {
        int Version = 2;
        std::vector<OldEntity> Entities;
        std::string MainCamera;
    };

    // Each file has a meta with this, and the references have it too, as the editor writes them. Otherwise it would be filled
    // in on import, which writes the file, and no old one would stay as it was.
    AssetID IdOfFile(const std::string& path)
    {
        return AssetID::FromName(AssetID::FromString("00000000-0000-4000-8000-00000000ffff"), path);
    }

    nlohmann::json Numbers(std::initializer_list<float> values)
    {
        return nlohmann::json(std::vector<float>(values));
    }

    std::string Text(const std::vector<OldEntity>& entities)
    {
        std::string text = "[";

        for (const OldEntity& entity : entities)
        {
            nlohmann::json node = { { "id", entity.Id }, { "name", entity.Name }, { "position", Numbers({ entity.Position.x, entity.Position.y, entity.Position.z }) },
                                    { "scale", Numbers({ entity.Scale.x, entity.Scale.y, entity.Scale.z }) } };

            node["rotation"] = entity.Degrees ? Numbers({ entity.Degrees->x, entity.Degrees->y, entity.Degrees->z })
                                              : Numbers({ entity.Rotation.x, entity.Rotation.y, entity.Rotation.z, entity.Rotation.w });

            if (!entity.Active)
                node["active"] = false;

            if (!entity.Instance.empty())
                node["instance"] = { { "guid", IdOfFile(entity.Instance).ToString() }, { "path", entity.Instance } };

            if (!entity.More.empty())
                node.update(nlohmann::json::parse(entity.More));

            if (!entity.Children.empty())
                node["children"] = nlohmann::json::parse(Text(entity.Children));

            text += (text.size() > 1 ? "," : "") + node.dump();
        }

        return text + "]";
    }

    std::string Text(const OldScene& scene)
    {
        return R"({ "version": )" + std::to_string(scene.Version) + (scene.MainCamera.empty() ? "" : R"(, "mainCamera": ")" + scene.MainCamera + '"')
             + R"(, "entities": )" + Text(scene.Entities) + " }";
    }

    // Where an entity was, and whether it was on
    struct Seen
    {
        std::string Path;
        glm::mat4 World{ 1.0f };
        bool Active = true;
    };

    // Scenes and models as they were before a scene had one top entity: an instance was an entity around all of what its
    // scene had
    struct OldProject
    {
        static constexpr const char* kEyes = "c37be064-0902-477e-ade5-332ee537e4b7";
        static constexpr const char* kHero = "e11a1253-e3ad-4260-b39b-c38f4b3ac7e0";
        static constexpr const char* kFirst = "c3763880-68eb-4651-9cef-eab4ddbbfc81";
        static constexpr const char* kLid = "3e381744-5f82-476e-8673-1149b74c6d65";
        static constexpr const char* kKnob = "d3ad87dd-1ec0-4131-b048-e80972d70cfb";

        TempFolder Temp;
        std::map<std::string, OldScene> Scenes;

        OldProject()
        {
            const glm::quat tilted = glm::normalize(glm::quat(0.8f, 0.1f, -0.5f, 0.3f));
            const glm::quat turned = glm::normalize(glm::quat(0.3f, -0.7f, 0.2f, 0.6f));
            const glm::mat4 crooked = glm::translate(glm::mat4(1.0f), glm::vec3(0.3f, -1.7f, 2.1f)) * glm::mat4_cast(tilted) * glm::scale(glm::mat4(1.0f), glm::vec3(1.3f, 0.7f, 2.9f));

            // A model whose only node has a scale
            AddModel("bench.glb", { { .Name = "SM_Bench", .OfModel = glm::scale(glm::mat4(1.0f), glm::vec3(0.7f)) } });
            AddModel("statue.glb", { { .Name = "Statue", .OfModel = crooked } });
            AddModel("set.glb", { { .Name = "Table", .OfModel = crooked, .Children = { { .Name = "Cup", .OfModel = glm::scale(crooked, glm::vec3(0.1f)) } } },
                                  { .Name = "Chair", .OfModel = glm::translate(glm::mat4(1.0f), glm::vec3(0.1f, 0.2f, 0.3f)) } });

            // One entity that is moved, turned, scaled and off
            AddScene("lid.scene", { .Entities = { { .Name = "Lid", .Id = kLid, .Position = { 0.1f, 1.3f, -0.7f }, .Rotation = tilted, .Scale = { 1.1f, 0.3f, 2.7f }, .Active = false,
                .Children = { { .Name = "Knob", .Id = kKnob, .Position = { 0.3f, 0.1f, 0.9f }, .Rotation = turned } } } } });

            // Several entities, with a model among them, and one that names another
            AddScene("room.scene", { .Entities = {
                { .Name = "Wall", .Id = "35763d80-fb6f-4a54-85ef-772df76ecbca", .Position = { 3.3f, 0.0f, 1.7f }, .More = R"({ "follower": { "target": "f582c35c-b680-4b44-b8fe-6ea0eef44346" } })" },
                { .Name = "Bench", .Id = "0a071f81-434f-4962-b552-ae280722261b", .Position = { -4.78f, 0.004f, 6.41f }, .Rotation = turned, .Instance = "bench.glb" },
                { .Name = "Lamp", .Id = "f582c35c-b680-4b44-b8fe-6ea0eef44346", .Scale = { 0.9f, 0.8f, 0.7f }, .Active = false } } });

            AddScene("empty.scene", {});

            // Its only entity is an instance
            AddScene("wrap.scene", { .Entities = { { .Name = "Wrapped", .Id = "fa95aa64-71a8-4c69-975e-0f7f31b39e13", .Position = { 0.7f, 0.0f, 0.3f }, .Rotation = tilted, .Scale = glm::vec3(1.7f), .Instance = "lid.scene" } } });

            // Version 1, with angles
            AddScene("hero.scene", { .Version = 1, .Entities = { { .Name = "Head", .Id = "8200a5ed-8259-44b5-b670-2c91c18db538", .Position = { 0.0f, 1.7f, 0.1f }, .Degrees = glm::vec3(-59.753746f, 59.036243f, -3.318875e-06f),
                .Children = { { .Name = "Eyes", .Id = kEyes, .Position = { 0.0f, 0.1f, 0.2f }, .Degrees = glm::vec3(12.3f, 90.0f, -45.0f), .More = R"({ "camera": {} })" } } } } });

            // Everything is placed with a transform of its own, and the lid twice
            const auto place = [&](const char* name, const char* id, const char* scene, float x) -> OldEntity
            {
                return { .Name = name, .Id = id, .Position = { x, 0.3f, -x * 0.7f }, .Rotation = turned, .Scale = { 1.0f, 1.3f, 0.7f }, .Instance = scene };
            };

            OldScene level{ .Entities = {
                place("First", kFirst, "lid.scene", 1.1f),
                { .Name = "Second", .Id = "f5b33a97-41a4-4f38-af6e-602dba11ef2d", .Scale = glm::vec3(3.3f), .Instance = "lid.scene" },
                place("Room", "8f6d611d-abda-465e-9460-16fbd642643c", "room.scene", 2.3f),
                place("Nothing", "0c499768-084d-4c3c-bb2c-055f3a9593b4", "empty.scene", 3.7f),
                place("Hero", kHero, "hero.scene", 4.1f),
                place("Wrap", "109af781-59c6-479e-a259-d5e1f86c5fc1", "wrap.scene", 5.9f),
                { .Name = "bench", .Id = "1a166800-2a10-48df-a99f-99ef4553ca3c", .Position = { -4.78f, 0.004f, 6.41f }, .Instance = "bench.glb" },
                place("Statue", "47dea799-8f8c-494f-a4eb-7e3ccbd796f8", "statue.glb", 7.7f),
                { .Name = "Group", .Id = "4460fd40-931b-4e2a-bc5a-11fde89e30f5", .Position = { 0.1f, 0.2f, 0.3f }, .Rotation = tilted, .Active = false,
                  .Children = { place("Set", "54193e30-f6a4-43e2-9f57-1d350ac8cc23", "set.glb", 8.3f) } } } };

            level.MainCamera = IdIn(kHero, "hero.scene", kEyes).ToString();
            level.Entities.push_back({ .Name = "Watcher", .Id = "e9888051-f70f-4ab4-9289-6ada0680c1db", .More = R"({ "follower": { "target": ")" + IdIn(kFirst, "lid.scene", kKnob).ToString() + R"(" } })" });
            AddScene("level.scene", std::move(level));

            // The same level of version 1, which has no quaternions
            AddScene("old_level.scene", { .Version = 1, .Entities = {
                { .Name = "Bench", .Id = "85829520-3c52-4dbd-8591-af756be9a4b7", .Position = { 1.1f, 2.2f, 3.3f }, .Scale = { 2.0f, 3.0f, 0.5f }, .Degrees = glm::vec3(190.0f, -45.5f, 370.0f), .Instance = "bench.glb" },
                { .Name = "Lid", .Id = "d671b121-0c90-4b80-a741-71376cea2381", .Position = { 0.1f, 0.0f, 0.0f }, .Degrees = glm::vec3(12.3f, 90.0f, -45.0f), .Instance = "lid.scene" } } });
        }

        // The id of the root of the scene: the one the upgrade gives an old file, and the one a model's import gives
        EntityID RootOf(const std::string& path) const
        {
            if (path.ends_with(".glb"))
                return { AssetID::FromName(IdOfFile(path), "root") };

            const std::vector<OldEntity>& entities = Scenes.at(path).Entities;
            const AssetID upgrades = AssetID::FromString("6f0c1b52-8f0e-4b57-9d5c-0a3f5d2e7c41");
            return { AssetID::FromName(upgrades, entities.empty() ? "" : entities[0].Id) };
        }

        EntityID IdIn(const std::string& instance, const std::string& scene, const std::string& entity) const
        {
            return InstancedEntityId(EntityID::FromString(instance), RootOf(scene), EntityID::FromString(entity));
        }

        void AddScene(const std::string& path, OldScene scene)
        {
            Temp.Write(path, Text(scene));
            WriteMeta(path);
            Scenes[path] = std::move(scene);
        }

        void WriteMeta(const std::string& path) const
        {
            Temp.Write(path + ".meta", R"({ "guid": ")" + IdOfFile(path).ToString() + R"(", "type": "Scene" })");
        }

        void AddModel(const std::string& path, std::vector<OldEntity> nodes)
        {
            const AssetID source = IdOfFile(path);

            crimson::tests::gltf::Model model = crimson::tests::gltf::Triangle();
            const auto add = [&](const auto& self, std::vector<OldEntity>& siblings, int parent, const std::string& above) -> void
            {
                for (OldEntity& node : siblings)
                {
                    node.Id = EntityID{ AssetID::FromName(source, "node:" + above + node.Name) }.ToString();

                    std::vector<float> matrix(&(*node.OfModel)[0][0], &(*node.OfModel)[0][0] + 16);
                    const int index = crimson::tests::gltf::AddNode(model, { { "name", node.Name }, { "mesh", 0 }, { "matrix", matrix } }, parent);
                    self(self, node.Children, index, above + node.Name + "/");
                }
            };
            add(add, nodes, -1, "");

            Temp.Write(path, crimson::tests::gltf::Glb(model));
            WriteMeta(path);
            Scenes[path] = { .Entities = std::move(nodes) };
        }

        void See(const std::vector<OldEntity>& entities, const std::string& path, const std::optional<glm::mat4>& parent, bool active, EntityID instance, EntityID root, std::unordered_map<EntityID, Seen>& seen) const
        {
            for (const OldEntity& entity : entities)
            {
                const EntityID own = EntityID::FromString(entity.Id);
                const EntityID id = instance ? InstancedEntityId(instance, root, own) : own;
                const Seen here{ path + "/" + entity.Name, parent ? *parent * entity.Local() : entity.Local(), active && entity.Active };

                REQUIRE(seen.emplace(id, here).second);

                if (!entity.Instance.empty())
                    See(Scenes.at(entity.Instance).Entities, here.Path, here.World, here.Active, id, RootOf(entity.Instance), seen);

                See(entity.Children, here.Path, here.World, here.Active, instance, root, seen);
            }
        }

        // The entities of the scene as they were: by id, with the products of the files' transforms
        std::unordered_map<EntityID, Seen> Before(const std::string& path) const
        {
            std::unordered_map<EntityID, Seen> seen;
            See(Scenes.at(path).Entities, path, std::nullopt, true, {}, {}, seen);
            return seen;
        }
    };

    // The old project, open the way it is after a start of the editor
    struct OpenProject
    {
        ProjectRuntime Runtime;
        AssetManager& Assets = Runtime.Assets();
        const TypeInfo* Follower = crimson::tests::RegisterScriptComponent(Runtime.Types(), "follower", "Follower", { { "target", "Target", EntityID{} } });
        Scene Live;

        explicit OpenProject(const OldProject& project) : Runtime(GetEngineResources(), RegisterEngineTypes, project.Temp.Path()) {}

        SceneID Open(const std::string& path)
        {
            const SceneID id = Assets.Load<SceneAsset>(path);
            REQUIRE(id);
            Live.Open(Assets.Get(id), Assets, id);
            return id;
        }

        void Save(const std::string& path)
        {
            const SceneID id = Open(path);
            REQUIRE(crimson::tests::SaveScene(Assets, id, Live));
        }

        void CheckLooksAsBefore(const OldProject& project, const std::string& path)
        {
            Open(path);
            const std::unordered_map<EntityID, Seen> before = project.Before(path);

            for (const auto& [id, seen] : before)
            {
                INFO(seen.Path);
                const ConstEntity entity = Live.FindEntity(id);
                REQUIRE(entity);
                CHECK(entity.Get<WorldTransformComponent>().Matrix == seen.World);
                CHECK(entity.Has<InactiveInHierarchyComponent>() != seen.Active);
            }

            CHECK(static_cast<size_t>(std::ranges::distance(Live.View<IdComponent>())) == before.size() + 1);
        }
    };
}

TEST_CASE_METHOD(OldProject, "Scenes made before look the same, whichever of them are saved", "[scene upgrades]")
{
    const std::vector<std::vector<std::string>> orders = {
        {}, // neither is saved
        { "level.scene", "old_level.scene" },
        { "lid.scene" },
        { "room.scene", "empty.scene", "hero.scene", "wrap.scene" },
        { "lid.scene", "level.scene" },
        { "level.scene", "lid.scene" },
        { "wrap.scene", "level.scene", "lid.scene", "old_level.scene", "hero.scene", "room.scene", "empty.scene", "level.scene" } };

    for (const std::vector<std::string>& saved : orders)
    {
        // Each from the files as they were
        for (const auto& [path, scene] : Scenes)
        {
            if (path.ends_with(".scene"))
                Temp.Write(path, Text(scene));
        }

        std::string order = "saved:";
        for (const std::string& path : saved)
        {
            order += " " + path;
            OpenProject(*this).Save(path);
        }

        INFO(order);

        // Open again in one go and after each other
        for (const auto& [path, scene] : Scenes)
        {
            if (path.ends_with(".scene"))
                OpenProject(*this).CheckLooksAsBefore(*this, path);
        }
    }
}

TEST_CASE_METHOD(OldProject, "A placed model whose node has a scale keeps it", "[scene upgrades]")
{
    // Its only node has it, which placing the model must not replace
    OpenProject project(*this);
    project.Open("level.scene");

    const ConstEntity bench = project.Live.FindEntity(EntityID::FromString("1a166800-2a10-48df-a99f-99ef4553ca3c"));
    REQUIRE(bench);

    const ConstEntity mesh = project.Live.GetEntity(bench.Get<RelationshipComponent>().Children.at(0));
    CHECK(mesh.Has<MeshRendererComponent>());

    glm::mat4 expected(0.7f);
    expected[3] = glm::vec4(-4.78f, 0.004f, 6.41f, 1.0f);
    CHECK(mesh.Get<WorldTransformComponent>().Matrix == expected);
}

TEST_CASE_METHOD(OldProject, "References and the main camera of scenes made before find the same entities, also once saved", "[scene upgrades]")
{
    for (int start = 0; start < 3; ++start)
    {
        OpenProject project(*this);
        project.Open("level.scene");
        Scene& scene = project.Live;

        const ConstEntity eyes = scene.FindEntity(IdIn(kHero, "hero.scene", kEyes));
        REQUIRE(eyes);
        CHECK(FindMainCamera(std::as_const(scene), scene.GetSettings().MainCamera) == eyes);

        const auto target = [&](EntityID id) { return crimson::tests::ScriptValue<EntityID>(scene.FindEntity(id), *project.Follower, "target"); };

        // From the level into an instance, and from an instance to its own
        CHECK(target(EntityID::FromString("e9888051-f70f-4ab4-9289-6ada0680c1db")) == IdIn(kFirst, "lid.scene", kKnob));

        const std::string room = "8f6d611d-abda-465e-9460-16fbd642643c";
        CHECK(target(IdIn(room, "room.scene", "35763d80-fb6f-4a54-85ef-772df76ecbca")) == IdIn(room, "room.scene", "f582c35c-b680-4b44-b8fe-6ea0eef44346"));

        if (start == 0)
            project.Save("level.scene");
        else if (start == 1)
            project.Save("room.scene");
    }
}

TEST_CASE("The entities of an older scene get one root above them, however many they are", "[scene upgrades]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = runtime.Assets();

    const std::string a = R"({ "id": "00000000-0000-4000-8000-0000000000a1", "name": "A", "position": [1, 2, 3], "light": {} })";
    const std::string b = R"({ "id": "00000000-0000-4000-8000-0000000000a2", "name": "B" })";

    const auto check = [&](const std::string& text, size_t count, std::string_view rootId)
    {
        INFO(text);

        // The same root each time an unsaved file is read, which a recovery copy is as well. Worked out by another program.
        for (int read = 0; read < 2; ++read)
        {
            const auto scene = assets.ParseAsset<SceneAsset>(text, "test");
            REQUIRE(scene);

            const ConstEntity root = scene->Entities.GetRoot();
            CHECK(root.Get<IdComponent>().Id.ToString() == rootId);
            CHECK_FALSE(root.Has<NameComponent>());
            CHECK_FALSE(root.Has<LightComponent>());
            CHECK(root.Get<TransformComponent>() == TransformComponent{});
            CHECK(UnderRoot(scene->Entities).size() == count);
        }
    };

    check(R"({ "version": 2, "entities": [ )" + a + " ] }", 1, "0b65137d-c209-51fe-afaf-39dfa7b56308");
    check(R"({ "version": 2, "entities": [ )" + a + ", " + b + " ] }", 2, "0b65137d-c209-51fe-afaf-39dfa7b56308");
    check(R"({ "version": 2, "entities": [] })", 0, "cf3deb37-9e67-5244-a0bd-c41b029e96a6");
    check(R"({ "version": 2 })", 0, "cf3deb37-9e67-5244-a0bd-c41b029e96a6");

    // What was refused still is
    const LogCounter errors(LogLevel::Error, "Invalid document 'test'");
    CHECK_FALSE(assets.ParseAsset<SceneAsset>(R"({ "version": 2, "entities": 3 })", "test"));
    CHECK_FALSE(assets.ParseAsset<SceneAsset>(R"({ "version": 2, "entities": { "name": "A" } })", "test"));
    CHECK(errors.Count() == 2);
}
