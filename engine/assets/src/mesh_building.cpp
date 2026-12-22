#include "crimson/assets/import/mesh_building.hpp"

#include <cstring>
#include <limits>
#include <type_traits>
#include <unordered_map>

namespace crimson
{
    namespace
    {
        template <typename T> requires std::is_trivially_copyable_v<T>
        void AppendSpan(std::string& bytes, const std::vector<T>& values)
        {
            AppendString(bytes, std::string_view(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T)));
        }

        template <typename T> requires std::is_trivially_copyable_v<T>
        bool ReadSpan(Reader& reader, std::vector<T>& values)
        {
            std::string bytes;
            if (!reader.ReadString(bytes) || bytes.size() % sizeof(T) != 0)
                return false;

            values.resize(bytes.size() / sizeof(T));
            std::memcpy(values.data(), bytes.data(), bytes.size());
            return true;
        }
    }

    Mesh WeldTriangles(std::span<const MeshVertex> corners, std::span<const uint32_t> triangleSlots, std::vector<std::string> slots)
    {
        Mesh mesh;
        mesh.MaterialSlots = std::move(slots);

        std::vector<MeshVertex> vertices;
        std::vector<std::vector<uint32_t>> indicesBySlot(mesh.MaterialSlots.size());
        std::unordered_map<std::string_view, uint32_t> welded;
        welded.reserve(corners.size());

        glm::vec3 bmin{  std::numeric_limits<float>::max() };
        glm::vec3 bmax{ -std::numeric_limits<float>::max() };

        for (size_t corner = 0; corner < corners.size(); ++corner)
        {
            const MeshVertex& v = corners[corner];
            const std::string_view bytes(reinterpret_cast<const char*>(&v), sizeof(MeshVertex));

            const auto [it, added] = welded.try_emplace(bytes, static_cast<uint32_t>(vertices.size()));
            if (added)
            {
                vertices.push_back(v);
                bmin = glm::min(bmin, v.Position);
                bmax = glm::max(bmax, v.Position);
            }

            indicesBySlot[triangleSlots[corner / 3]].push_back(it->second);
        }

        std::vector<uint32_t> indices;
        for (size_t slot = 0; slot < indicesBySlot.size(); ++slot)
        {
            if (indicesBySlot[slot].empty()) continue;

            SubMesh sub;
            sub.FirstIndex   = static_cast<uint32_t>(indices.size());
            sub.IndexCount   = static_cast<uint32_t>(indicesBySlot[slot].size());
            sub.MaterialSlot = static_cast<uint32_t>(slot);
            mesh.SubMeshes.push_back(sub);

            indices.insert(indices.end(), indicesBySlot[slot].begin(), indicesBySlot[slot].end());
        }

        // No vertices has no bounds to speak of, rather than an inside-out box
        mesh.Bounds = vertices.empty() ? MeshBounds{} : MeshBounds{ bmin, bmax };
        mesh.Vertices = std::move(vertices);
        mesh.Indices = std::move(indices);
        return mesh;
    }

    void AppendGeometry(std::string& bytes, const Mesh& mesh)
    {
        AppendSpan(bytes, mesh.Vertices);
        AppendSpan(bytes, mesh.Indices);
        AppendSpan(bytes, mesh.SubMeshes);
        Append<MeshBounds>(bytes, mesh.Bounds);

        Append<uint64_t>(bytes, mesh.MaterialSlots.size());
        for (const std::string& slot : mesh.MaterialSlots)
            AppendString(bytes, slot);
    }

    bool ReadGeometry(Reader& reader, Mesh& mesh)
    {
        if (!ReadSpan(reader, mesh.Vertices) || !ReadSpan(reader, mesh.Indices) || !ReadSpan(reader, mesh.SubMeshes) || !reader.Read(mesh.Bounds))
            return false;

        uint64_t slots = 0;
        if (!reader.Read(slots) || slots > reader.Remaining())
            return false;

        mesh.MaterialSlots.resize(static_cast<size_t>(slots));
        for (std::string& slot : mesh.MaterialSlots)
        {
            if (!reader.ReadString(slot))
                return false;
        }

        return true;
    }
}
