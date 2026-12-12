#include "crimson_editor/panels/mesh_sections.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "crimson_editor/panels/asset_field.hpp"
#include "crimson_editor/ui/property_fields.hpp"

namespace crimson::editor
{
    bool MeshDetailsSection::Draw(AssetDraw<Mesh>& draw)
    {
        if (!ui::props::BeginTable("##MeshDetails"))
            return false;

        if (const Mesh* mesh = draw.Asset)
        {
            uint64_t indices = 0;
            for (const SubMesh& subMesh : mesh->SubMeshes)
                indices += subMesh.IndexCount;

            const auto vector = [](const glm::vec3& v)
            {
                std::array<char, 64> text{};
                std::snprintf(text.data(), text.size(), "%.2f, %.2f, %.2f", v.x, v.y, v.z);
                return std::string(text.data());
            };

            ui::props::Text("Triangles", std::to_string(indices / 3));
            ui::props::Text("Sub-meshes", std::to_string(mesh->SubMeshes.size()));
            ui::props::Text("Bounds Min", vector(mesh->Bounds.Min));
            ui::props::Text("Bounds Max", vector(mesh->Bounds.Max));

            const std::vector<std::string>& slots = mesh->MaterialSlots;
            if (const ui::props::List list("Material Slots", slots.size()); list)
            {
                for (size_t index = 0; index < slots.size(); ++index)
                    ui::props::Text(("Slot " + std::to_string(index)).c_str(), slots[index]);
            }
        }

        if (!draw.Info.Companions.empty())
            DrawCompanions(draw.Context, draw.Info);

        ui::props::EndTable();
        return false;
    }

    void DrawCompanions(EditorContext& context, const AssetInfo& info)
    {
        const ui::props::List list("Companions", info.Companions.size());
        if (!list)
            return;

        const AssetDatabase& database = context.Session.GetAssets().Database();

        for (const AssetCompanion& companion : info.Companions)
        {
            ui::props::BeginRow(companion.Name.c_str());

            // One that was deleted stays on the list, as it isn't made again, and shows as missing
            const AssetInfo* asset = database.GetInfo(companion.Id);
            ReadOnlyAssetField("##Asset", context, asset ? asset->Type : AssetType{}, companion.Id);

            ui::props::EndRow(false);
        }
    }
}
