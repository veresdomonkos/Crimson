#pragma once
#include <filesystem>
#include <string>
#include <string_view>

#include <crimson/asset_manager/assets/mesh.hpp>

#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/panels/asset_type_registry.hpp"
#include "crimson_editor/ui/property_fields.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    // How big the mesh is and what it is made of
    class MeshDetailsSection final : public AssetSection<Mesh>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Details"; }
        bool Draw(AssetDraw<Mesh>& draw) override;
    };

    // The names of the materials the mesh's sub-meshes use
    class MeshSlotsSection final : public AssetSection<Mesh>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Material Slots"; }
        bool Draw(AssetDraw<Mesh>& draw) override;
    };

    // The files an import made besides the asset, which can be selected. Any kind that makes some has it, and it is there
    // too when the asset itself didn't import.
    template <typename T>
    class CompanionsSection final : public AssetSection<T>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Companions"; }
        [[nodiscard]] bool Visible(const AssetDraw<T>& draw) const override { return !draw.Info.Companions.empty(); }

        // Selecting one isn't an edit, so even an engine asset's can be
        [[nodiscard]] bool EditsAsset() const override { return false; }

        bool Draw(AssetDraw<T>& draw) override
        {
            if (!ui::props::BeginTable("##Companions"))
                return false;

            if (const ui::props::List list("Companions", draw.Info.Companions.size()); list)
            {
                const AssetDatabase& database = draw.Context.Session.GetAssets().Database();

                for (const AssetCompanion& companion : draw.Info.Companions)
                {
                    ui::props::BeginRow(companion.Name.c_str());

                    // One that was deleted stays on the list, as it isn't made again
                    if (const AssetInfo* asset = database.GetInfo(companion.Id))
                    {
                        if (ui::Selectable(std::filesystem::path(asset->Path).filename().string(), false))
                            draw.Context.Session.SelectAsset(companion.Id);
                    }
                    else
                    {
                        ui::Text("(deleted)", ui::TextStyle::Muted);
                    }

                    ui::props::EndRow(false);
                }
            }

            ui::props::EndTable();
            return false;
        }
    };
}
