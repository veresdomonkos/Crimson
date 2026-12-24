#pragma once
#include <expected>
#include <string>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/scene/project/input_actions.hpp"
#include "crimson/scene/scene_asset.hpp"

namespace crimson
{
    // Input actions in a project file that can't be read. The section is kept to be written back as it was, as a missing asset's
    // reference is.
    struct UnreadableActions
    {
        std::string Error;
        nlohmann::ordered_json Section;

        bool operator==(const UnreadableActions&) const = default;
    };

    // What project.crimson holds besides the project's identity, read once the assets are there, shared by everyone on the project
    struct ProjectSettings
    {
        // The scene a built game starts with. It is not the one the editor opens, which is per user.
        SceneID MainScene;

        // Also for a project that never said any. One that has none says so, with an empty list.
        std::expected<InputActions, UnreadableActions> Input = input_actions::Starter();

        bool operator==(const ProjectSettings&) const = default;
    };

    namespace project_settings
    {
        // Each reference is read like one in an asset file, so a missing one is kept as a missing id. It never throws,
        // and a section that isn't an object reads as defaults. Each setting is read on its own, whatever is wrong with another.
        [[nodiscard]] ProjectSettings Read(const nlohmann::ordered_json& section, const AssetDatabase& assets);

        // An empty main scene and the starter's input actions are left out, so that opening a project doesn't change its file.
        // What is missing or can't be read is written back as it was.
        [[nodiscard]] nlohmann::ordered_json Write(const ProjectSettings& settings, const AssetDatabase& assets);
    }
}
