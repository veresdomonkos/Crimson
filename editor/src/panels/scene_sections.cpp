#include "crimson_editor/panels/scene_sections.hpp"

#include <crimson/scene/scene_instances.hpp>

#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    void InstantiateScene(EditorContext& context, AssetID scene, const glm::vec3& position)
    {
        AssetManager& assets = context.Session.GetAssets();
        const SceneID id = assets.Database().As<Scene>(scene);

        // What it shows is the scene's own entities, so it has to be imported to copy them
        assets.Load(id);

        const Entity entity = CreateSceneInstance(id, context.Session.GetScene(), {}, assets.Components(), assets, context.Session.GetSceneAsset());
        if (!entity)
            return;

        entity.GetComponent<TransformComponent>().Position = position;

        context.Session.GetSceneEdits().RecordCreated(entity);
        context.Session.SelectEntity(entity);
    }

    bool SceneHintSection::Draw(AssetDraw<Scene>&)
    {
        ui::WrappedText("Double-click it to open it, or drag it into the Scene view to use it in another scene", ui::theme::TextMuted);
        return false;
    }
}
