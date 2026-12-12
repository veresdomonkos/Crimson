#pragma once
#include <string_view>

#include <crimson/asset_manager/assets/mesh.hpp>

#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/panels/asset_type_registry.hpp"

namespace crimson::editor
{
    // How big the mesh is and what it is made of, with its material slots and companions as lists under the same header.
    // It is there too when the mesh didn't import but has companions.
    class MeshDetailsSection final : public AssetSection<Mesh>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Details"; }
        [[nodiscard]] bool Visible(const AssetDraw<Mesh>& draw) const override { return draw.Asset || !draw.Info.Companions.empty(); }

        // It only shows what the import made, and its lists fold and its companions are clicked even on an engine mesh
        [[nodiscard]] bool EditsAsset() const override { return false; }

        bool Draw(AssetDraw<Mesh>& draw) override;
    };

    // The files an import made besides the asset, as a list of read-only asset fields, which show them when clicked. Drawn
    // in an open props table, by any kind that makes some.
    void DrawCompanions(EditorContext& context, const AssetInfo& info);
}
