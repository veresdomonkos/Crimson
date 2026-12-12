#include "crimson_editor/panels/mesh_sections.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

#include "crimson_editor/ui/property_fields.hpp"

namespace crimson::editor
{
    bool MeshDetailsSection::Draw(AssetDraw<Mesh>& draw)
    {
        const Mesh& mesh = *draw.Asset;

        uint64_t indices = 0;
        for (const SubMesh& subMesh : mesh.SubMeshes)
            indices += subMesh.IndexCount;

        if (!ui::props::BeginTable("##MeshDetails"))
            return false;

        const auto vector = [](const glm::vec3& v)
        {
            std::array<char, 64> text{};
            std::snprintf(text.data(), text.size(), "%.2f, %.2f, %.2f", v.x, v.y, v.z);
            return std::string(text.data());
        };

        ui::props::Text("Triangles", std::to_string(indices / 3));
        ui::props::Text("Sub-meshes", std::to_string(mesh.SubMeshes.size()));
        ui::props::Text("Bounds Min", vector(mesh.Bounds.Min));
        ui::props::Text("Bounds Max", vector(mesh.Bounds.Max));
        ui::props::EndTable();
        return false;
    }

    bool MeshSlotsSection::Draw(AssetDraw<Mesh>& draw)
    {
        if (!ui::props::BeginTable("##MeshSlots"))
            return false;

        const std::vector<std::string>& slots = draw.Asset->MaterialSlots;

        if (const ui::props::List list("Material Slots", slots.size()); list)
        {
            for (size_t index = 0; index < slots.size(); ++index)
                ui::props::Text(("Slot " + std::to_string(index)).c_str(), slots[index]);
        }

        ui::props::EndTable();
        return false;
    }
}
