#pragma once
#include <optional>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/inspector/inspector_view.hpp"

namespace crimson::editor
{
    // The Inspector's view of the selected asset: what every asset shares, which is its header, and then the view of what it is
    class AssetInspector
    {
    public:
        explicit AssetInspector(EditorContext& context) : m_context(context) {}

        void Draw(AssetID id);

        // When no asset is shown, for what is pending in its view to be finished
        void Leave();
    private:
        void DrawHeader(const AssetInfo& info);

        EditorContext& m_context;

        // Made again when another asset is selected, which the old one is told of
        std::optional<InspectorView> m_view;
    };
}
