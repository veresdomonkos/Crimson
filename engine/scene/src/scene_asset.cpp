#include "crimson/scene/scene_asset.hpp"

#include <unordered_map>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/assets/asset_builder.hpp"
#include "crimson/types/field_builder.hpp"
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
            .In(&SceneAsset::Settings, [](FieldBuilder<SceneAsset, SceneSettings>& settings)
            {
                settings.Field("environment.ambient", "Ambient", &SceneSettings::Ambient)
                    .In(&SceneSettings::PostProcessing, [](FieldBuilder<SceneAsset, PostProcessSettings>& postProcessing)
                    {
                        postProcessing
                            .Field("environment.exposure", "Exposure", &PostProcessSettings::Exposure)
                            .Field("environment.toneMapper", "Tone Mapper", &PostProcessSettings::Mapper);
                    })
                    .Field("mainCamera", "Main Camera", &SceneSettings::MainCamera);
            })
            .Field("entities", "Entities", &SceneAsset::Entities)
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

            for (const FieldInfo& field : TypeOf<SceneAsset>().Fields)
            {
                if (const EntityFieldFacet* facet = field.Facets.Find<EntityFieldFacet>(); facet && facet->RetargetEntities)
                    facet->RetargetEntities(&scene, types, follow);
            }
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
