#pragma once
#include <memory>

#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/panels/asset_type_registry.hpp"

namespace crimson::editor
{
    // The Inspector's view of the selected asset: what every asset shares, which is its header, and then the view its type
    // makes. The view is bound to the asset, so it is made again when another is selected.
    class AssetInspector
    {
    public:
        explicit AssetInspector(EditorContext& context) : m_context(context) {}

        void Draw(AssetID id);

        // Nothing is selected, or no asset: finishes what the view was waiting for, and lets go of it
        void Leave();
    private:
        void DrawHeader(const AssetInfo& info);
    private:
        EditorContext& m_context;
        std::unique_ptr<AssetView> m_view;
    };
}
