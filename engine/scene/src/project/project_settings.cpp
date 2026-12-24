#include "crimson/scene/project/project_settings.hpp"

#include <utility>

#include "crimson/assets/asset_references.hpp"

namespace crimson::project_settings
{
    // A new setting is one member of ProjectSettings, and a line here and in Write
    ProjectSettings Read(const nlohmann::ordered_json& section, const AssetDatabase& assets)
    {
        ProjectSettings settings;

        if (!section.is_object())
            return settings;

        if (const auto scene = section.find("mainScene"); scene != section.end())
            settings.MainScene = asset_references::Read<SceneAsset>(assets, *scene, "project.crimson main scene");

        if (const auto input = section.find("input"); input != section.end())
        {
            std::expected<InputActions, std::string> actions = input_actions::Read(*input);
            if (actions)
                settings.Input = std::move(*actions);
            else
                settings.Input = std::unexpected(UnreadableActions{ .Error = std::move(actions.error()), .Section = *input });
        }

        return settings;
    }

    nlohmann::ordered_json Write(const ProjectSettings& settings, const AssetDatabase& assets)
    {
        nlohmann::ordered_json section = nlohmann::ordered_json::object();

        if (settings.MainScene)
            section["mainScene"] = asset_references::Write(assets, settings.MainScene);

        if (!settings.Input)
            section["input"] = settings.Input.error().Section;
        else if (*settings.Input != input_actions::Starter())
            section["input"] = input_actions::Write(*settings.Input);

        return section;
    }
}
