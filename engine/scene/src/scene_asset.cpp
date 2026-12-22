#include "crimson/scene/scene_asset.hpp"

#include <unordered_map>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/assets/asset_builder.hpp"
#include "crimson/assets/import_source.hpp"
#include "crimson/core/file_read.hpp"
#include "crimson/core/log.hpp"
#include "crimson/scene/entity_copy.hpp"
#include "crimson/scene/entity_fields.hpp"
#include "crimson/types/type_builder.hpp"
#include "crimson/scene/scene_file.hpp"

namespace crimson
{
    constexpr std::string_view kNewSceneTemplate = "engine/scenes/internal/SC_NewScene.scene";

    // Refuses one saved by a newer version, for a file that can't be read to be left alone rather than saved over
    static bool CheckScene(SceneAsset& scene, ImportSource& source)
    {
        if (scene.Version < 1 || scene.Version > scene_files::kVersion)
        {
            LOG_ERROR("[Scene] '{}' has version {}, and this editor reads up to {}", source.Info().Path, scene.Version, scene_files::kVersion);
            return false;
        }

        return true;
    }

    void TypeDescription<SceneAsset>::Describe(TypeBuilder<SceneAsset>& type)
    {
        type.Facet<AssetBuilder<SceneAsset>>(std::vector<std::string>{ ".scene" })
            .Icon("clapperboard")
            .Color({ 0.70f, 0.50f, 0.36f })
            .Field("version", "Version", &SceneAsset::Version)
            .Field("environment.ambient", "Ambient", [](const SceneAsset& scene) -> const auto& { return scene.Settings.Ambient; })
            .Field("environment.exposure", "Exposure", [](const SceneAsset& scene) -> const auto& { return scene.Settings.PostProcessing.Exposure; })
            .Field("environment.toneMapper", "Tone Mapper", [](const SceneAsset& scene) -> const auto& { return scene.Settings.PostProcessing.Mapper; })
            .Field("mainCamera", "Main Camera", [](const SceneAsset& scene) -> const auto& { return scene.Settings.MainCamera; })
            .Body({
                .Key = "entities",
                .Read = [](const Json& body, MutAnyPtr asset, const ReadPlace& at) { scene_entities::Read(body, asset.As<SceneAsset>().Entities, at); },
                .Write = [](ConstAnyPtr asset, const AssetDatabase& assets) { return scene_entities::Write(asset.As<SceneAsset>().Entities, assets); },
                .VisitValues = [](ConstAnyPtr asset, const TypeRegistry& types, const std::function<void(ConstAnyPtr)>& visit) { scene_entities::VisitValues(asset.As<SceneAsset>().Entities, types, visit); },
                .VisitJson = scene_entities::VisitJson,
                .FillIds = scene_entities::FillIds })
            .Check(CheckScene)
            .Creatable(scene_files::New);
    }

    namespace scene_files
    {
        void GiveNewIds(SceneAsset& scene, const TypeRegistry& types)
        {
            const std::unordered_map<EntityID, EntityID> renamed = RenewEntityIds(scene.Entities);

            // An id that names no entity of the scene stays as it is
            const EntityRetarget follow = [&renamed](EntityID id)
            {
                const auto found = renamed.find(id);
                return found != renamed.end() ? found->second : id;
            };

            // The main camera, which is a field, and then what the entities name
            RetargetEntities(MutAnyPtr(&scene), follow);
            scene_entities::RetargetEntities(scene.Entities, types, follow);
        }

        std::optional<SceneAsset> New(const AssetManager& assets)
        {
            const AssetID id = assets.Database().FindId(kNewSceneTemplate);
            const EmbeddedFile* embedded = id ? assets.Database().GetEmbedded(id) : nullptr;

            std::optional<std::string> text = embedded ? std::optional(std::string(embedded->Text())) : ReadFile(assets.Database().GetFilePath(id));
            std::optional<SceneAsset> scene = text ? assets.ParseAsset<SceneAsset>(*text, kNewSceneTemplate) : std::nullopt;

            if (!scene)
            {
                LOG_ERROR("[Scene] Can't read {}, which a new scene is made from", kNewSceneTemplate);
                return std::nullopt;
            }

            // The template's ids are its own, so each new scene gets new ones, for two new scenes not to share any
            GiveNewIds(*scene, assets.Types());
            return scene;
        }
    }
}
