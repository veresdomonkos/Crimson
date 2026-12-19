#include <tiny_obj_loader.h>

#include "crimson/assets/mesh.hpp"

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <string_view>
#include <utility>

#include "crimson/assets/import_source.hpp"

#include "crimson/core/log.hpp"
#include "crimson/types/type_builder.hpp"

#include "crimson/assets/import/binary_io.hpp"
#include "crimson/assets/import/imported_materials.hpp"
#include "mtl_materials.hpp"
#include "crimson/assets/import/mesh_building.hpp"
#include "crimson/assets/import/mesh_tangents.hpp"
#include "crimson/assets/asset_builder.hpp"

namespace crimson
{
    namespace
    {
        // The subfolder of the import cache
        constexpr std::string_view kObjCacheKind = "obj";

        // What an .obj and its .mtl files say, which is what the cache keeps. The materials are as the .mtl files have them,
        // as what they are made into depends on assets that the files this was read from don't.
        struct ImportedModel
        {
            Mesh Geometry;
            std::vector<tinyobj::material_t> Materials; // in the order of the .mtl files
        };

        std::string WriteModel(const ImportedModel& model)
        {
            std::string bytes;
            AppendGeometry(bytes, model.Geometry);

            Append<uint64_t>(bytes, model.Materials.size());
            for (const tinyobj::material_t& mtl : model.Materials)
                AppendMtl(bytes, mtl);

            return bytes;
        }

        // Nothing if the bytes aren't what WriteModel made
        std::optional<ImportedModel> ReadModel(std::string_view bytes)
        {
            Reader reader(bytes);
            ImportedModel model;

            if (!ReadGeometry(reader, model.Geometry))
                return std::nullopt;

            uint64_t materials = 0;
            if (!reader.Read(materials) || materials > reader.Remaining())
                return std::nullopt;

            model.Materials.resize(static_cast<size_t>(materials));
            for (tinyobj::material_t& mtl : model.Materials)
            {
                if (!ReadMtl(reader, mtl))
                    return std::nullopt;
            }

            if (!reader.AtEnd())
                return std::nullopt;

            return model;
        }

        // The model in the .obj, with the materials of its .mtl files, which are read through the source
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
                LOG_ERROR("[ObjImporter] '{}': {}", name, error);
                return std::nullopt;
            }
            if (!warning.empty())
                LOG_WARN("[ObjImporter] '{}': {}", name, warning);

            Mesh mesh;

            for (const auto& m : materials)
                mesh.MaterialSlots.push_back(m.name);
            if (mesh.MaterialSlots.empty())
                mesh.MaterialSlots.push_back("default");

            // Every triangle's corners first, as the tangents depend on the triangles around a vertex. They are welded after.
            std::vector<MeshVertex> corners;
            std::vector<uint32_t> triangleSlots;

            for (const auto& shape : shapes)
            {
                const auto& idx = shape.mesh.indices;

                for (size_t face = 0; face < idx.size() / 3; ++face)
                {
                    const int matId = shape.mesh.material_ids[face];
                    const uint32_t slot = (matId >= 0 && static_cast<size_t>(matId) < mesh.MaterialSlots.size())
                                        ? static_cast<uint32_t>(matId) : 0;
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
                LOG_ERROR("[ObjImporter] '{}': no geometry", name);
                return std::nullopt;
            }

            ComputeTangents(corners, !attrib.texcoords.empty());

            mesh = WeldTriangles(corners, triangleSlots, std::move(mesh.MaterialSlots));

            LOG_INFO("[ObjImporter] '{}': {} vertices, {} indices, {} submeshes",
                     name, mesh.Vertices.size(), mesh.Indices.size(), mesh.SubMeshes.size());

            return ImportedModel{ .Geometry = std::move(mesh), .Materials = std::move(materials) };
        }
    }

    bool ObjImporter::Import(ImportSource& source, ImportOutputs& outputs) const
    {
        const auto file = source.Read();
        if (!file)
            return false;

        // Reading the .obj and working out its tangents is what takes the time, so what it is made into is kept
        std::optional<ImportedModel> model;

        if (const std::optional<std::string> hit = source.FindCached(kObjCacheKind, *file))
            model = ReadModel(*hit);

        if (!model)
        {
            model = ReadObj(*file, FlipV, source);
            if (!model)
                return false;

            source.StoreCached(kObjCacheKind, *file, source.Dependencies(), WriteModel(*model));
        }

        // After the entry is stored, so that the textures the materials name are dependencies of this import and not of the
        // entry: they hold ids, which aren't in the files the entry is made from, and a texture's file changing is no reason
        // to read the .obj again
        const ShaderDefaults lit = DefaultsOf(source.Database(), kLitShaderPath);
        const std::string folder = FolderOf(source.Info().Path);

        // The materials the .mtl files name are sub-assets named after them, in the slot order
        for (const tinyobj::material_t& mtl : model->Materials)
            outputs.Sub(mtl.name, MaterialFromMtl(mtl, lit, folder, source));

        outputs.Main(std::move(model->Geometry));
        return true;
    }

    void TypeDescription<Mesh>::Describe(TypeBuilder<Mesh>& type)
    {
        type.Facet<AssetBuilder<Mesh>>()
            .Icon("box")
            .Color({ 0.38f, 0.54f, 0.68f });
    }

    void TypeDescription<ObjImporter>::Describe(TypeBuilder<ObjImporter>& type)
    {
        type.Facet<ImporterBuilder<ObjImporter>>(std::vector<std::string>{ ".obj" })
            .Produces<Mesh>()
            .Field("flipV", "Flip V", &ObjImporter::FlipV)
            .SubAssets<Material>("materials", "Materials", &ObjImporter::Materials);
    }
}
