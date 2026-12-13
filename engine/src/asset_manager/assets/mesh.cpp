#include <tiny_obj_loader.h>

#include "crimson/asset_manager/assets/mesh.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <limits>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>

#include "crimson/asset_manager/asset_references.hpp"
#include "crimson/asset_manager/import_source.hpp"

#include "crimson/core/log.hpp"
#include "crimson/types/type_builder.hpp"

#include "asset_manager/binary_io.hpp"
#include "asset_manager/mtl_materials.hpp"
#include "asset_manager/importers/mesh_tangents.hpp"
#include "types/native_types.hpp"

namespace crimson
{
    namespace
    {
        // The subfolder of the import cache
        constexpr std::string_view kMeshCacheKind = "meshes";

        // What an .obj and its .mtl files are made into, which is what the cache keeps
        struct ImportedModel
        {
            Mesh Geometry;
            std::vector<std::pair<std::string, Material>> Materials; // by name, in the order of the .mtl files
        };

        // The folder an asset is in, with a slash at the end, or empty at the top
        std::string FolderOf(const std::string& path)
        {
            const size_t folderEnd = path.rfind('/');
            return folderEnd == std::string::npos ? std::string{} : path.substr(0, folderEnd + 1);
        }

        template <typename T>
        void AppendSpan(std::string& bytes, const std::vector<T>& values)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            AppendString(bytes, std::string_view(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T)));
        }

        template <typename T>
        bool ReadSpan(Reader& reader, std::vector<T>& values)
        {
            std::string bytes;
            if (!reader.ReadString(bytes) || bytes.size() % sizeof(T) != 0)
                return false;

            values.resize(bytes.size() / sizeof(T));
            std::memcpy(values.data(), bytes.data(), bytes.size());
            return true;
        }

        // The materials are written as their files are, by their fields, so their references find their assets again
        std::string WriteModel(const ImportedModel& model, const DocumentContext& context)
        {
            std::string bytes;
            AppendSpan(bytes, model.Geometry.Vertices);
            AppendSpan(bytes, model.Geometry.Indices);
            AppendSpan(bytes, model.Geometry.SubMeshes);
            Append<MeshBounds>(bytes, model.Geometry.Bounds);

            Append<uint64_t>(bytes, model.Geometry.MaterialSlots.size());
            for (const std::string& slot : model.Geometry.MaterialSlots)
                AppendString(bytes, slot);

            const TypeRegistration* material = context.Types.Find<Material>();
            Append<uint64_t>(bytes, model.Materials.size());

            for (const auto& [name, data] : model.Materials)
            {
                AppendString(bytes, name);
                AppendString(bytes, material ? documents::Dump(documents::WriteFields(material->Fields, &data, context)) : std::string());
            }

            return bytes;
        }

        // Nothing if the bytes aren't what WriteModel made
        std::optional<ImportedModel> ReadModel(std::string_view bytes, const DocumentContext& context, std::string_view name)
        {
            const TypeRegistration* material = context.Types.Find<Material>();
            if (!material)
                return std::nullopt;

            Reader reader(bytes);
            ImportedModel model;

            if (!ReadSpan(reader, model.Geometry.Vertices) || !ReadSpan(reader, model.Geometry.Indices) || !ReadSpan(reader, model.Geometry.SubMeshes) || !reader.Read(model.Geometry.Bounds))
                return std::nullopt;

            uint64_t slots = 0;
            if (!reader.Read(slots) || slots > reader.Remaining())
                return std::nullopt;

            model.Geometry.MaterialSlots.resize(static_cast<size_t>(slots));
            for (std::string& slot : model.Geometry.MaterialSlots)
            {
                if (!reader.ReadString(slot))
                    return std::nullopt;
            }

            uint64_t materials = 0;
            if (!reader.Read(materials) || materials > reader.Remaining())
                return std::nullopt;

            for (uint64_t index = 0; index < materials; ++index)
            {
                std::string materialName;
                std::string text;
                if (!reader.ReadString(materialName) || !reader.ReadString(text))
                    return std::nullopt;

                const std::optional<nlohmann::ordered_json> file = ReadJsonObject(text, name);
                Material data;
                if (!file || !documents::ReadFields(material->Fields, *file, &data, context, name))
                    return std::nullopt;

                model.Materials.emplace_back(std::move(materialName), std::move(data));
            }

            if (!reader.AtEnd())
                return std::nullopt;

            return model;
        }

        // The model in the .obj, with what its .mtl files make of the materials, which are read through the source
        std::optional<ImportedModel> ReadObj(const std::string& file, bool flipV, ImportSource& source)
        {
            const std::string& name = source.Info().Path;

            std::istringstream stream(file);
            MaterialFolderReader materialReader(source.File().parent_path(), [&source](const std::filesystem::path& path) { return source.Read(path); });

            tinyobj::attrib_t attrib;
            std::vector<tinyobj::shape_t> shapes;
            std::vector<tinyobj::material_t> materials;
            std::string warning, error;

            if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warning, &error, &stream, &materialReader))
            {
                LOG_ERROR("[MeshImporter] '{}': {}", name, error);
                return std::nullopt;
            }
            if (!warning.empty())
                LOG_WARN("[MeshImporter] '{}': {}", name, warning);

            Mesh mesh;

            for (const auto& m : materials)
                mesh.MaterialSlots.push_back(m.name);
            if (mesh.MaterialSlots.empty())
                mesh.MaterialSlots.push_back("default");

            // Every triangle's corners first, as the tangents depend on the triangles around a vertex. They are welded after.
            std::vector<MeshVertex> corners;
            std::vector<size_t> triangleSlots;

            for (const auto& shape : shapes)
            {
                const auto& idx = shape.mesh.indices;

                for (size_t face = 0; face < idx.size() / 3; ++face)
                {
                    const int matId = shape.mesh.material_ids[face];
                    const size_t slot = (matId >= 0 && static_cast<size_t>(matId) < mesh.MaterialSlots.size())
                                      ? static_cast<size_t>(matId) : 0;
                    triangleSlots.push_back(slot);

                    glm::vec3 faceNormal{ 0.0f, 1.0f, 0.0f };
                    if (idx[face * 3].normal_index < 0)
                    {
                        glm::vec3 p[3];
                        for (int k = 0; k < 3; ++k)
                        {
                            const int vi = idx[face * 3 + k].vertex_index;
                            p[k] = { attrib.vertices[3 * vi], attrib.vertices[3 * vi + 1], attrib.vertices[3 * vi + 2] };
                        }
                        const glm::vec3 n = glm::cross(p[1] - p[0], p[2] - p[0]);
                        if (glm::dot(n, n) > 1e-12f) faceNormal = glm::normalize(n);
                    }

                    for (int k = 0; k < 3; ++k)
                    {
                        const auto& i = idx[face * 3 + k];
                        const bool hasNormal = i.normal_index >= 0;

                        MeshVertex v{};
                        v.Position = { attrib.vertices[3 * i.vertex_index],
                                       attrib.vertices[3 * i.vertex_index + 1],
                                       attrib.vertices[3 * i.vertex_index + 2] };
                        v.Normal = hasNormal
                            ? glm::vec3{ attrib.normals[3 * i.normal_index],
                                         attrib.normals[3 * i.normal_index + 1],
                                         attrib.normals[3 * i.normal_index + 2] }
                            : faceNormal;
                        if (i.texcoord_index >= 0)
                        {
                            const float u = attrib.texcoords[2 * i.texcoord_index];
                            const float t = attrib.texcoords[2 * i.texcoord_index + 1];
                            v.UV = { u, flipV ? 1.0f - t : t };
                        }

                        corners.push_back(v);
                    }
                }
            }

            if (corners.empty())
            {
                LOG_ERROR("[MeshImporter] '{}': no geometry", name);
                return std::nullopt;
            }

            ComputeTangents(corners, !attrib.texcoords.empty());

            // Corners that came out the same are one vertex. Ones that only differ in their tangent, at a seam where the UVs
            // are mirrored, stay apart.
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

            mesh.Bounds = { bmin, bmax };

            mesh.Vertices = std::move(vertices);
            mesh.Indices = std::move(indices);

            LOG_INFO("[MeshImporter] '{}': {} vertices, {} indices, {} submeshes",
                     name, mesh.Vertices.size(), mesh.Indices.size(), mesh.SubMeshes.size());

            ImportedModel model{ .Geometry = std::move(mesh) };
            const std::string folder = FolderOf(name);

            for (const tinyobj::material_t& mtl : materials)
                model.Materials.emplace_back(mtl.name, MaterialFromMtl(mtl, folder, source.Database()));

            return model;
        }
    }

    bool MeshImporter::Import(ImportSource& source, ImportOutputs& outputs) const
    {
        const auto file = source.Read();
        if (!file)
            return false;

        // Reading the .obj and working out its tangents is what takes the time, so what it is made into is kept
        const uint64_t key = source.CacheKey(*file);
        const DocumentContext context{ source.Database(), source.Database().Types() };
        std::optional<ImportedModel> model;

        if (const std::optional<ImportCacheHit> hit = source.FindCached(kMeshCacheKind, key))
            model = ReadModel(hit->Bytes, context, source.Info().Path);

        if (!model)
        {
            model = ReadObj(*file, FlipV, source);
            if (!model)
                return false;

            source.StoreCached(kMeshCacheKind, key, source.Dependencies(), WriteModel(*model, context));
        }

        // The materials the .mtl files name are sub-assets named after them, in the slot order
        for (auto& [name, material] : model->Materials)
            outputs.Sub(std::move(name), std::move(material));

        outputs.Main(std::move(model->Geometry));
        return true;
    }

    void RegisterMeshTypes(TypeRegistry& types)
    {
        types.Register<Mesh>("Mesh", "Mesh")
            .Asset()
            .Icon("box")
            .Color({ 0.38f, 0.54f, 0.68f });

        types.Register<MeshImporter>("MeshImporter", "Mesh Importer")
            .Importer({ ".obj" })
            .Produces<Mesh>()
            .Field("flipV", "Flip V", &MeshImporter::FlipV)
            .SubAssets<Material>("materials", "Materials", &MeshImporter::Materials);
    }
}
