#include "crimson/asset_manager/assets/scene.hpp"

#include <unordered_map>

#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/asset_manager/field_builder.hpp"
#include "crimson/core/file_read.hpp"
#include "crimson/core/log.hpp"
#include "crimson/scene/component_registry.hpp"
#include "crimson/scene/scene_file.hpp"

namespace crimson
{
    constexpr std::string_view kNewSceneTemplate = "engine/scenes/internal/SC_NewScene.scene";

    void AssetTraits<Scene>::Fields(FieldBuilder<Scene>& fields)
    {
        fields.Field("version", "Version", &Scene::Version)
            .In(&Scene::Settings, [](FieldBuilder<SceneSettings>& settings)
            {
                settings.Field("environment.ambient", "Ambient", &SceneSettings::Ambient)
                    .In(&SceneSettings::PostProcessing, [](FieldBuilder<PostProcessSettings>& postProcessing)
                    {
                        postProcessing
                            .Field("environment.exposure", "Exposure", &PostProcessSettings::Exposure)
                            .Field("environment.toneMapper", "Tone Mapper", &PostProcessSettings::Mapper);
                    })
                    .Field("mainCamera", "Main Camera", &SceneSettings::MainCamera);
            })
            .Field("entities", "Entities", &Scene::m_entities);
    }

    std::optional<Scene> AssetTraits<Scene>::Import(Scene document, ImportSource& source)
    {
        if (document.Version < 1 || document.Version > scene_files::kVersion)
        {
            LOG_ERROR("[Scene] '{}' has version {}, and this editor reads up to {}", source.Info().Path, document.Version, scene_files::kVersion);
            return std::nullopt;
        }

        return std::optional<Scene>(std::move(document));
    }

    namespace scene_files
    {
        void GiveNewIds(Scene& scene)
        {
            std::unordered_map<EntityID, EntityID> renamed;

            for (const auto [handle, name] : scene.GetRegistry().view<NameComponent>().each())
            {
                const EntityID id = EntityID::Generate();
                renamed.emplace(name.Id, id);
                name.Id = id;
            }

            if (const auto camera = renamed.find(scene.Settings.MainCamera); camera != renamed.end())
                scene.Settings.MainCamera = camera->second;
        }

        std::optional<Scene> New(const AssetManager& assets)
        {
            const AssetID id = assets.Database().FindId(kNewSceneTemplate);
            const EmbeddedFile* embedded = id ? assets.Database().GetEmbedded(id) : nullptr;

            std::optional<std::string> text = embedded ? std::optional(std::string(embedded->Text())) : ReadFile(assets.Database().GetFilePath(id));
            std::optional<Scene> scene = text ? assets.ParseDocument<Scene>(*text, kNewSceneTemplate) : std::nullopt;

            if (!scene)
            {
                LOG_ERROR("[Scene] Can't read {}, which a new scene is made from", kNewSceneTemplate);
                return std::nullopt;
            }

            // The template's ids are its own, so each new scene gets new ones, for two new scenes not to share any
            GiveNewIds(*scene);
            return scene;
        }
    }
}
