#include "crimson/asset_manager/importers/scene_importer.hpp"

#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    constexpr std::string_view kNewSceneTemplate = "engine/scenes/internal/SC_NewScene.scene";

    std::span<const std::string_view> SceneImporter::Extensions() const
    {
        static constexpr std::string_view exts[] = { ".scene" };
        return exts;
    }

    std::optional<std::string> SceneImporter::NewFile(const AssetManager& assets) const
    {
        // The template's ids are its own, so each new scene gets new ones, for two new scenes not to share any
        std::optional<SceneData> data = assets.Read(assets.Database().Find<SceneAsset>(kNewSceneTemplate));
        if (!data)
        {
            LOG_ERROR("[SceneImporter] Can't read {}", kNewSceneTemplate);
            return std::nullopt;
        }

        scene_data::GiveNewIds(*data);
        return scene_data::Write(*data, assets);
    }

    std::optional<std::string> SceneImporter::AddMissingIds(const AssetSource& source, const AssetManager& assets) const
    {
        const std::optional<std::string> text = source.Read();
        if (!text)
            return std::nullopt;

        const std::optional<std::string> ids = scene_data::AddMissingIds(*text);
        const std::optional<std::string> guids = scene_data::AddMissingGuids(ids.value_or(*text), assets, source.Info.Path);
        return guids ? guids : ids;
    }

    std::optional<std::string> SceneImporter::UpdateReferences(const AssetSource& source, const std::unordered_map<std::string, AssetID>& moved, const AssetManager& assets) const
    {
        const std::optional<std::string> text = source.Read();
        return text ? scene_data::UpdateReferences(*text, moved, assets) : std::nullopt;
    }
}
