#pragma once
#include <memory>
#include <vector>

#include <crimson/scene/component_builder.hpp>
#include <crimson/types/type_registry.hpp>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/inspector/inspector_view.hpp"
#include "crimson/editor/panels/asset_inspector.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/panel.hpp"

namespace crimson::editor
{
    // The component the Inspector draws in the slot of its header, or null if none is. A slot has at most one.
    [[nodiscard]] const TypeInfo* HeaderType(const TypeRegistry& types, HeaderSlot slot);

    class InspectorPanel : public ui::Panel
    {
    public:
        explicit InspectorPanel(EditorContext& context)
            : ui::Panel({ .Title = "Inspector", .Icon = ui::icons::kTransform, .Slot = ui::DockSlot::Right }),
              m_context(context), m_assetInspector(context) {}
    protected:
        void Draw() override;
    private:
        void DrawHeader(ConstEntity entity);

        // Any registered component, from its registration, with a view for each that is kept while the entity is selected
        void DrawComponents(ConstEntity entity);

        void DrawUnknownComponents(ConstEntity entity);
        void DrawSceneInstance(ConstEntity entity);
        void DrawAddComponent(ConstEntity entity);
    private:
        EditorContext& m_context;
        AssetInspector m_assetInspector;

        // What was selected when it was drawn last
        ConstEntity m_shownEntity;
        AssetID m_shownAsset;

        ConstEntity m_viewedEntity;
        uint64_t m_viewedTypes = 0;
        std::vector<std::unique_ptr<InspectorView>> m_componentViews;

        // Of the component in the header's title slot, for the entity that is selected
        std::unique_ptr<InspectorView> m_titleView;
    };
}
