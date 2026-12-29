#include "crimson/editor/project_state.hpp"

#include <fstream>

#include <crimson/core/log.hpp>
#include <nlohmann/json.hpp>

namespace crimson::editor::project_state
{
    static SceneState ReadScene(const nlohmann::json& json)
    {
        SceneState scene;

        for (const auto& id : json.value("closed", nlohmann::json::array()))
            scene.Closed.insert(EntityID::FromString(id.get<std::string>()));

        if (const auto camera = json.find("camera"); camera != json.end())
        {
            const nlohmann::json& position = camera->at("position");

            scene.Camera = CameraState{
                .Position = { position.at(0).get<float>(), position.at(1).get<float>(), position.at(2).get<float>() },
                .Yaw = camera->at("yaw").get<float>(),
                .Pitch = camera->at("pitch").get<float>(),
                .PivotDistance = camera->at("pivotDistance").get<float>(),
                .Orthographic = camera->value("orthographic", false)
            };
        }

        return scene;
    }

    ProjectState Load(const std::filesystem::path& file)
    {
        std::ifstream stream(file);
        if (!stream)
            return {}; // the project was never left

        try
        {
            const nlohmann::json json = nlohmann::json::parse(stream);

            ProjectState state;
            state.AssetsFolder = json.value("assetsFolder", std::string());
            state.FoldedSections = json.value("foldedSections", std::set<std::string>{});

            // items() only refers to the object, which GCC 13 destroys before the loop unless it is named
            const nlohmann::json scenes = json.value("scenes", nlohmann::json::object());
            for (const auto& [id, scene] : scenes.items())
                state.Scenes[AssetID::FromString(id)] = ReadScene(scene);

            return state;
        }
        catch (const std::exception& e)
        {
            LOG_WARN("[Editor] Ignoring how the project was left, in {}: {}", file.string(), e.what());
            return {};
        }
    }

    void Save(const std::filesystem::path& file, const ProjectState& state)
    {
        nlohmann::json scenes = nlohmann::json::object();

        for (const auto& [id, scene] : state.Scenes)
        {
            nlohmann::json closed = nlohmann::json::array();
            for (const EntityID entity : scene.Closed)
                closed.push_back(entity.ToString());

            nlohmann::json& json = scenes[id.ToString()] = { { "closed", std::move(closed) } };

            if (const std::optional<CameraState>& camera = scene.Camera)
            {
                json["camera"] = { { "position", { camera->Position.x, camera->Position.y, camera->Position.z } },
                                   { "yaw", camera->Yaw }, { "pitch", camera->Pitch }, { "pivotDistance", camera->PivotDistance },
                                   { "orthographic", camera->Orthographic } };
            }
        }

        const nlohmann::json json = { { "assetsFolder", state.AssetsFolder }, { "foldedSections", state.FoldedSections }, { "scenes", std::move(scenes) } };

        std::ofstream stream(file);
        stream << json.dump(2) << '\n';
        stream.close();

        if (!stream)
            LOG_WARN("[Editor] Can't save how the project was left to {}", file.string());
    }
}
