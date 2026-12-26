#include <crimson/scene/scene_asset.hpp>

#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    namespace
    {
        // A scene is shown by the Hierarchy and the Inspector's entity view, so all there is to say here is what to do with it
        class SceneAddon final : public InspectorAddon
        {
        public:
            void Sections(SectionList& sections, InspectorDraw&) override
            {
                sections.Add("Scene", false, [] { ui::Text("Drag it into the Scene view or the Hierarchy to use it in another scene", ui::TextStyle::Muted); });
            }
        };

        class ScenePlugin final : public TypePlugin
        {
        public:
            bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<SceneAsset>(); }
            std::unique_ptr<InspectorAddon> MakeAddon() const override { return std::make_unique<SceneAddon>(); }

            bool HasOpen() const override { return true; }

            // The editor opens the project's scenes, as the files they are. The engine's can only be used, and so can one that a
            // model's import makes, which is made again from the model's file, so nothing done to it would be kept.
            bool CanOpen(const AssetInfo& asset, EditorContext& editor) const override { return editor.Session.GetAssets().CanSave(asset.Id); }

            void Open(const AssetInfo& asset, EditorContext& editor) const override
            {
                editor.Session.OpenScene(editor.Session.GetAssets().Database().As<SceneAsset>(asset.Id));
            }

            bool MakesFromDrop() const override { return true; }

            // An instance of it
            ConstEntity MakeFromDrop(const AssetInfo& asset, EditorContext& editor, ConstEntity parent) const override
            {
                const SceneID source = editor.Session.GetAssets().Database().As<SceneAsset>(asset.Id);
                return editor.Session.GetSceneEditor().CreateInstance(source, parent);
            }
        };
    }

    std::unique_ptr<TypePlugin> MakeScenePlugin()
    {
        return std::make_unique<ScenePlugin>();
    }
}
