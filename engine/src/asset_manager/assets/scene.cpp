#include "crimson/asset_manager/assets/scene.hpp"

#include <unordered_map>

#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/asset_manager/field_builder.hpp"
#include "crimson/asset_manager/import_source.hpp"
#include "crimson/core/file_read.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_builder.hpp"
#include "crimson/scene/scene_file.hpp"

#include "types/native_types.hpp"

namespace crimson
{
    constexpr std::string_view kNewSceneTemplate = "engine/scenes/internal/SC_NewScene.scene";

    // Refuses one saved by a newer version, for a file that can't be read to be left alone rather than saved over
    static bool CheckScene(Scene& scene, ImportSource& source)
    {
        if (scene.Version < 1 || scene.Version > scene_files::kVersion)
        {
            LOG_ERROR("[Scene] '{}' has version {}, and this editor reads up to {}", source.Info().Path, scene.Version, scene_files::kVersion);
            return false;
        }

        return true;
    }

    void RegisterSceneTypes(TypeRegistry& types)
    {
        types.Register<Scene>("Scene", "Scene")
            .Asset({ ".scene" })
            .Icon("clapperboard")
            .Color({ 0.70f, 0.50f, 0.36f })
            .Field("version", "Version", &Scene::Version)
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
            .Field("entities", "Entities", &Scene::m_entities)
            .Check(CheckScene)
            .Creatable(scene_files::New);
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
            std::optional<Scene> scene = text ? assets.ParseAsset<Scene>(*text, kNewSceneTemplate) : std::nullopt;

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
