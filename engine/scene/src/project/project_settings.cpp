#include "crimson/scene/project/project_settings.hpp"

#include <utility>

#include "crimson/assets/asset_references.hpp"

namespace crimson::project_settings
{
    template <typename T>
    static std::expected<T, UnreadableSection> OrUnreadable(std::expected<T, std::string> read, const nlohmann::ordered_json& section)
    {
        return std::move(read).transform_error([&](std::string error) { return UnreadableSection{ .Error = std::move(error), .Section = section }; });
    }

    // A new setting is one member of ProjectSettings, and a line here and in Write
    ProjectSettings Read(const nlohmann::ordered_json& section, const AssetDatabase& assets)
    {
        ProjectSettings settings;

        if (!section.is_object())
            return settings;

        if (const auto scene = section.find("mainScene"); scene != section.end())
            settings.MainScene = asset_references::Read<SceneAsset>(assets, *scene, "project.crimson main scene");

        if (const auto input = section.find("input"); input != section.end())
            settings.Input = OrUnreadable(input_actions::Read(*input), *input);

        if (const auto physics = section.find("physics"); physics != section.end())
            settings.Physics = OrUnreadable(physics_settings::Read(*physics), *physics);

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

        if (!settings.Physics)
            section["physics"] = settings.Physics.error().Section;
        else if (*settings.Physics != physics_settings::Starter())
            section["physics"] = physics_settings::Write(*settings.Physics);

        return section;
    }
}
