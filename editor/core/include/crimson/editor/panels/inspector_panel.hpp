#pragma once
#include <memory>
#include <vector>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/inspector/inspector_view.hpp"
#include "crimson/editor/panels/asset_inspector.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/panel.hpp"

namespace crimson::editor
{
    class InspectorPanel : public ui::Panel
    {
    public:
        explicit InspectorPanel(EditorContext& context)
            : ui::Panel({ .Title = "Inspector", .Icon = ui::icons::kTransform, .Slot = ui::DockSlot::Right }),
              m_context(context), m_assetInspector(context) {}
    protected:
        void Draw() override;
    private:
        void DrawHeader(Entity entity);

        // Any registered component, from its registration, with a view for each that is kept while the entity is selected
        void DrawComponents(Entity entity);

        void DrawUnknownComponents(Entity entity);
        void DrawSceneInstance(Entity entity);
        void DrawAddComponent(Entity entity);
    private:
        EditorContext& m_context;
        AssetInspector m_assetInspector;

        Entity m_viewedEntity;
        uint64_t m_viewedTypes = 0;
        std::vector<std::unique_ptr<InspectorView>> m_componentViews;

        // Of the component in the header's title slot, for the entity that is selected
        std::unique_ptr<InspectorView> m_titleView;
    };
}
