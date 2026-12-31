#pragma once
#include <filesystem>
#include <unordered_map>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>

#include <glm/vec3.hpp>

#include <crimson/reflection/asset_id.hpp>
#include <crimson/reflection/entity_id.hpp>

namespace crimson::editor
{
    // Where the Scene view's camera is, and what it orbits
    struct CameraState
    {
        glm::vec3 Position{ 0.0f };
        float Yaw = 0.0f; // degrees
        float Pitch = 0.0f;
        float PivotDistance = 0.0f;
        bool Orthographic = false;

        bool operator==(const CameraState&) const = default;
    };

    // How a scene was left
    struct SceneState
    {
        std::unordered_set<EntityID> Closed; // entities whose children the Hierarchy doesn't show
        std::optional<CameraState> Camera;

        bool operator==(const SceneState&) const = default;
    };

    // How a user left a project, kept in its data folder, so it never changes the project's own files
    struct ProjectState
    {
        std::string AssetsFolder;            // the one the Assets panel shows, empty for the top
        std::set<std::string> FoldedSections; // of the Inspector, by title
        std::unordered_map<AssetID, SceneState> Scenes; // by the scene's asset

        bool operator==(const ProjectState&) const = default;
    };

    namespace project_state
    {
        // A file that isn't there gives the defaults, and so does one that can't be read, with a warning
        [[nodiscard]] ProjectState Load(const std::filesystem::path& file);

        // Warns if the file can't be written
        void Save(const std::filesystem::path& file, const ProjectState& state);
    }
}
