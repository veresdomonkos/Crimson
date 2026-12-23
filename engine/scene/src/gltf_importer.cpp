#include <cgltf.h>

#include "crimson/scene/scene_asset.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <glm/gtc/type_ptr.hpp>
#include <nlohmann/json.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/import_source.hpp"
#include "crimson/core/log.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/types/type_builder.hpp"

#include "gltf_materials.hpp"
#include "crimson/assets/import/imported_materials.hpp"
#include "crimson/assets/import/mesh_building.hpp"
#include "crimson/assets/import/mesh_tangents.hpp"
#include "crimson/assets/import/texture_decoding.hpp"
#include "crimson/assets/asset_builder.hpp"

namespace fs = std::filesystem;

namespace crimson
{
    namespace
    {
        // The subfolder of the import cache
        constexpr std::string_view kGltfCacheKind = "gltf";

        // The name of the slot a primitive without a material has, which no output is called
        constexpr std::string_view kNoMaterialSlot = "default";

        // The required extensions that are read. A texture transform is warned about where a material has one.
        constexpr std::array<std::string_view, 3> kSupportedExtensions = { "KHR_mesh_quantization", "KHR_materials_emissive_strength", "KHR_texture_transform" };

        struct DataDeleter
        {
            void operator()(cgltf_data* data) const { cgltf_free(data); }
        };

        using GltfData = std::unique_ptr<cgltf_data, DataDeleter>;

        struct FreeDeleter
        {
            void operator()(void* memory) const { std::free(memory); }
        };

        // What a file read through the source is given to cgltf as. cgltf frees what it was given with these, and the path it asks
        // for is UTF-8, which path takes as char8_t.
        cgltf_result ReadThroughSource(const cgltf_memory_options*, const cgltf_file_options* options, const char* path, cgltf_size* size, void** data)
        {
            ImportSource& source = *static_cast<ImportSource*>(options->user_data);

            const std::optional<std::string> bytes = source.Read(fs::path(std::u8string(reinterpret_cast<const char8_t*>(path))));
            if (!bytes)
                return cgltf_result_file_not_found;

            // A file shorter than the size it is given is cut short. 0 is as much as there is.
            const size_t wanted = size && *size ? static_cast<size_t>(*size) : bytes->size();
            if (bytes->size() < wanted)
                return cgltf_result_io_error;

            void* copy = std::malloc(std::max<size_t>(wanted, 1));
            if (!copy)
                return cgltf_result_out_of_memory;

            std::memcpy(copy, bytes->data(), wanted);
            if (size)
                *size = wanted;

            *data = copy;
            return cgltf_result_success;
        }

        void ReleaseRead(const cgltf_memory_options*, const cgltf_file_options*, void* data)
        {
            std::free(data);
        }

        std::string_view Describe(cgltf_result result)
        {
            switch (result)
            {
                case cgltf_result_data_too_short: return "the data is too short, as the file is cut off or something points past what it has";
                case cgltf_result_unknown_format: return "the format isn't one it knows";
                case cgltf_result_invalid_json:   return "the JSON is invalid";
                case cgltf_result_invalid_gltf:   return "it isn't valid glTF";
                case cgltf_result_file_not_found: return "a file it refers to isn't there";
                case cgltf_result_io_error:       return "a file it refers to can't be read, or is shorter than it says";
                case cgltf_result_out_of_memory:  return "it is out of memory";
                case cgltf_result_legacy_gltf:    return "it is glTF 1.0, and only 2.0 is read";
                default:                          return "it can't be read";
            }
        }

        // Whether every extension that the model can't be shown without is one that is read
        bool ReadsRequiredExtensions(const cgltf_data& data, std::string_view name)
        {
            std::string unsupported;

            for (cgltf_size i = 0; i < data.extensions_required_count; ++i)
            {
                const std::string_view extension = data.extensions_required[i];
                if (std::ranges::find(kSupportedExtensions, extension) == kSupportedExtensions.end())
                    unsupported += (unsupported.empty() ? "" : ", ") + std::string(extension);
            }

            if (!unsupported.empty())
                LOG_ERROR("[GltfImporter] '{}': it needs {}, which aren't read", name, unsupported);

            return unsupported.empty();
        }

        // The file read and checked, with its buffers loaded. Nothing, with the reason logged, if it can't be.
        GltfData Load(const std::string& file, cgltf_options& options, ImportSource& source)
        {
            const std::string& name = source.Info().Path;

            cgltf_data* parsed = nullptr;
            cgltf_result result = cgltf_parse(&options, file.data(), file.size(), &parsed);
            if (result != cgltf_result_success)
            {
                LOG_ERROR("[GltfImporter] '{}': can't read it, as {}", name, Describe(result));
                return nullptr;
            }

            GltfData data(parsed);

            // Before its buffers, so that a file that is refused isn't read any further
            if (!ReadsRequiredExtensions(*data, name))
                return nullptr;

            // A buffer's file is looked for beside the model's own
            const std::u8string path = source.File().u8string();
            result = cgltf_load_buffers(&options, data.get(), reinterpret_cast<const char*>(path.c_str()));
            if (result != cgltf_result_success)
            {
                LOG_ERROR("[GltfImporter] '{}': can't load its buffers, as {}", name, Describe(result));
                return nullptr;
            }

            result = cgltf_validate(data.get());
            if (result != cgltf_result_success)
            {
                LOG_ERROR("[GltfImporter] '{}': it is invalid, as {}", name, Describe(result));
                return nullptr;
            }

            return data;
        }

        // The id the model hands out for an output: what its row has, which is empty for none, or the sub-asset it is called
        // otherwise
        template <typename A>
        TypedAssetID<A> OutputId(const std::map<std::string, TypedAssetID<A>>& remap, const AssetDatabase& database, AssetID source, const std::string& name)
        {
            if (const auto found = remap.find(name); found != remap.end())
                return found->second;

            return database.PlannedOutput<A>(source, name);
        }

        // Hands out names, each only once across everything the import makes, as an output's id comes from its name
        class UniqueNames
        {
        public:
            UniqueNames() { m_used.emplace(kNoMaterialSlot); }

            std::string Take(const std::string& wanted)
            {
                std::string name = wanted;
                for (int number = 2; !m_used.insert(name).second; ++number)
                    name = wanted + " (" + std::to_string(number) + ")";

                return name;
            }

        private:
            std::unordered_set<std::string> m_used;
        };

        // The name the output of the glTF thing at an index has when it has none of its own
        std::string NameOf(const char* name, const char* fallback, size_t index)
        {
            return name && *name ? std::string(name) : fallback + std::to_string(index);
        }

        bool IsDataUri(const char* uri)
        {
            return uri && std::strncmp(uri, "data:", 5) == 0;
        }

        // A texture that is part of the model's own file, in a buffer view or in a data URI, and so has no asset of its own
        bool IsEmbedded(const cgltf_image& image)
        {
            return image.buffer_view || IsDataUri(image.uri);
        }

        // What the model's images are used as, and what each is called as an output
        struct EmbeddedImage
        {
            bool UsedAsColor = false;
            bool UsedAsData = false;
            std::string ColorName; // the sRGB texture, for the slots that hold colors
            std::string DataName;  // the linear one, for the others. When both are used it is the second, called "<name> (linear)".
            std::optional<Texture> Decoded;
        };

        // The bytes of an embedded image, for as long as this lives
        struct ImageBytes
        {
            std::string_view Bytes;
            std::unique_ptr<void, FreeDeleter> Owned;
        };

        std::optional<ImageBytes> ReadEmbedded(const cgltf_image& image, const cgltf_options& options, std::string_view name, std::string_view imageName)
        {
            if (image.buffer_view)
            {
                const uint8_t* bytes = cgltf_buffer_view_data(image.buffer_view);
                if (!bytes)
                {
                    LOG_ERROR("[GltfImporter] '{}': the data of image '{}' isn't there", name, imageName);
                    return std::nullopt;
                }

                return ImageBytes{ std::string_view(reinterpret_cast<const char*>(bytes), image.buffer_view->size), nullptr };
            }

            // "data:<type>;base64,<data>"
            const char* comma = std::strchr(image.uri, ',');
            if (!comma || comma - image.uri < 7 || std::strncmp(comma - 7, ";base64", 7) != 0)
            {
                LOG_ERROR("[GltfImporter] '{}': image '{}' is a data URI that isn't base64, which isn't read", name, imageName);
                return std::nullopt;
            }

            const char* text = comma + 1;
            const size_t length = std::strlen(text);
            const size_t padding = length >= 2 ? (text[length - 1] == '=') + (text[length - 2] == '=') : 0;
            const size_t size = length * 3 / 4 - padding;

            void* decoded = nullptr;
            if (cgltf_load_buffer_base64(&options, size, text, &decoded) != cgltf_result_success)
            {
                LOG_ERROR("[GltfImporter] '{}': the data URI of image '{}' isn't valid base64", name, imageName);
                return std::nullopt;
            }

            std::unique_ptr<void, FreeDeleter> owned(decoded);
            return ImageBytes{ std::string_view(static_cast<const char*>(decoded), size), std::move(owned) };
        }

        // Whether a texture's own settings have it sRGB, which a texture does unless its meta says it isn't
        bool IsSrgb(const std::optional<std::string>& meta)
        {
            if (!meta)
                return true;

            const nlohmann::json json = nlohmann::json::parse(*meta, nullptr, false);
            const auto settings = json.is_object() ? json.find("settings") : json.end();
            if (settings == json.end() || !settings->is_object())
                return true;

            const auto srgb = settings->find("srgb");
            return srgb == settings->end() || !srgb->is_boolean() || srgb->get<bool>();
        }

        // What of a mesh the scene needs to know, which the mesh itself is given to the outputs for
        struct MeshInfo
        {
            std::vector<std::string> Slots;
            bool HasTriangles = false;
        };

        std::string WriteMeshes(const std::vector<Mesh>& meshes)
        {
            std::string bytes;
            Append<uint32_t>(bytes, static_cast<uint32_t>(meshes.size()));

            for (const Mesh& mesh : meshes)
                AppendGeometry(bytes, mesh);

            return bytes;
        }

        // Nothing if the bytes aren't what WriteMeshes made of this many
        std::optional<std::vector<Mesh>> ReadMeshes(std::string_view bytes, size_t expected)
        {
            Reader reader(bytes);

            uint32_t count = 0;
            if (!reader.Read(count) || count != expected)
                return std::nullopt;

            std::vector<Mesh> meshes(count);
            for (Mesh& mesh : meshes)
            {
                if (!ReadGeometry(reader, mesh))
                    return std::nullopt;
            }

            if (!reader.AtEnd())
                return std::nullopt;

            return meshes;
        }

        // The floats of an accessor that has the type, which are the values whatever they are stored as
        std::optional<std::vector<float>> Unpack(const cgltf_accessor* accessor, cgltf_type type)
        {
            if (!accessor || accessor->type != type)
                return std::nullopt;

            std::vector<float> floats(accessor->count * cgltf_num_components(type));
            if (cgltf_accessor_unpack_floats(accessor, floats.data(), floats.size()) != floats.size())
                return std::nullopt;

            return floats;
        }

        // The triangles of a primitive appended as corners, three to a triangle, in the slot. False, with the reason logged, if
        // it isn't made of what it says.
        bool AppendPrimitive(const cgltf_primitive& primitive, uint32_t slot, std::string_view name, std::string_view meshName, std::vector<MeshVertex>& corners, std::vector<uint32_t>& triangleSlots)
        {
            const auto fail = [&](std::string_view reason)
            {
                LOG_ERROR("[GltfImporter] '{}': mesh '{}' has {}", name, meshName, reason);
                return false;
            };

            const cgltf_accessor* positionAccessor = cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0);
            const std::optional<std::vector<float>> positions = Unpack(positionAccessor, cgltf_type_vec3);
            if (!positions)
                return fail("a primitive with no readable POSITION");

            const cgltf_accessor* normalAccessor = cgltf_find_accessor(&primitive, cgltf_attribute_type_normal, 0);
            const cgltf_accessor* uvAccessor = cgltf_find_accessor(&primitive, cgltf_attribute_type_texcoord, 0);
            const cgltf_accessor* tangentAccessor = cgltf_find_accessor(&primitive, cgltf_attribute_type_tangent, 0);

            const std::optional<std::vector<float>> normals = Unpack(normalAccessor, cgltf_type_vec3);
            const std::optional<std::vector<float>> uvs = Unpack(uvAccessor, cgltf_type_vec2);
            const std::optional<std::vector<float>> tangents = Unpack(tangentAccessor, cgltf_type_vec4);

            if (normalAccessor && !normals)
                return fail("a NORMAL that isn't a readable vec3");
            if (uvAccessor && !uvs)
                return fail("a TEXCOORD_0 that isn't a readable vec2");
            if (tangentAccessor && !tangents)
                return fail("a TANGENT that isn't a readable vec4");

            const size_t vertexCount = positionAccessor->count;

            std::vector<uint32_t> indices;
            if (primitive.indices)
            {
                indices.resize(primitive.indices->count);
                if (cgltf_accessor_unpack_indices(primitive.indices, indices.data(), sizeof(uint32_t), indices.size()) != indices.size())
                    return fail("indices that can't be read");
            }
            else
            {
                indices.resize(vertexCount);
                std::iota(indices.begin(), indices.end(), 0u);
            }

            if (indices.size() % 3 != 0)
                return fail("a number of indices that isn't a multiple of 3");

            if (std::ranges::any_of(indices, [&](uint32_t index) { return index >= vertexCount; }))
                return fail("an index past its vertices");

            const size_t firstCorner = corners.size();

            for (size_t triangle = 0; triangle < indices.size() / 3; ++triangle)
            {
                std::array<MeshVertex, 3> triangleCorners{};

                for (size_t k = 0; k < 3; ++k)
                {
                    const size_t index = indices[triangle * 3 + k];
                    MeshVertex& v = triangleCorners[k];

                    v.Position = glm::make_vec3(positions->data() + index * 3);
                    if (normals)
                        v.Normal = glm::make_vec3(normals->data() + index * 3);
                    if (uvs)
                        v.UV = glm::make_vec2(uvs->data() + index * 2);
                    if (tangents)
                        v.Tangent = glm::make_vec4(tangents->data() + index * 4);
                }

                // Without normals every corner has the triangle's, as an .obj without them does
                if (!normals)
                {
                    glm::vec3 faceNormal{ 0.0f, 1.0f, 0.0f };
                    const glm::vec3 n = glm::cross(triangleCorners[1].Position - triangleCorners[0].Position, triangleCorners[2].Position - triangleCorners[0].Position);
                    if (glm::dot(n, n) > 1e-12f)
                        faceNormal = glm::normalize(n);

                    for (MeshVertex& v : triangleCorners)
                        v.Normal = faceNormal;
                }

                corners.insert(corners.end(), triangleCorners.begin(), triangleCorners.end());
                triangleSlots.push_back(slot);
            }

            // Tangents that the file gives are the ones its normal maps were baked against
            if (!tangents)
                ComputeTangents(std::span<MeshVertex>(corners).subspan(firstCorner), uvs.has_value());

            return true;
        }

        // The mesh of a glTF mesh, in its own space. Its slots are the names of the materials its primitives use, in the order
        // they are first used, and "default" for one that has none. Nothing if it can't be made.
        std::optional<Mesh> BuildMesh(const cgltf_data& data, const cgltf_mesh& mesh, const std::vector<std::string>& materialNames, std::string_view name, std::string_view meshName)
        {
            std::vector<std::string> slots;
            std::vector<MeshVertex> corners;
            std::vector<uint32_t> triangleSlots;

            for (cgltf_size i = 0; i < mesh.primitives_count; ++i)
            {
                const cgltf_primitive& primitive = mesh.primitives[i];

                if (primitive.type != cgltf_primitive_type_triangles)
                {
                    LOG_WARN("[GltfImporter] '{}': mesh '{}' has a primitive that isn't a list of triangles, which isn't imported", name, meshName);
                    continue;
                }

                const std::string slotName = primitive.material ? materialNames[cgltf_material_index(&data, primitive.material)] : std::string(kNoMaterialSlot);

                auto slot = std::ranges::find(slots, slotName);
                if (slot == slots.end())
                    slot = slots.insert(slots.end(), slotName);

                if (!AppendPrimitive(primitive, static_cast<uint32_t>(slot - slots.begin()), name, meshName, corners, triangleSlots))
                    return std::nullopt;
            }

            return WeldTriangles(corners, triangleSlots, std::move(slots));
        }

        // What of the file makes names the same wherever the nodes come from: the name of a node, or of its mesh, or "Node"
        std::string NodeName(const cgltf_node& node, const std::vector<std::string>& meshNames, const cgltf_data& data)
        {
            if (node.name && *node.name)
                return node.name;

            return node.mesh ? meshNames[cgltf_mesh_index(&data, node.mesh)] : "Node";
        }

        // A name as one part of a path, which keeps "A/B" from being "A" with "B" in it, and "A[2]" from being the second "A"
        std::string EscapePathPart(const std::string& name)
        {
            std::string escaped;
            for (const char c : name)
            {
                if (c == '\\' || c == '/' || c == '[')
                    escaped += '\\';

                escaped += c;
            }

            return escaped;
        }

        // The scene of the model's node tree, which is under a root of its own. A node can't be the root, as an instance of the
        // model has a transform of its own, which would take the place of the node's.
        class SceneBuilder
        {
        public:
            SceneBuilder(const GltfImporter& settings, const AssetDatabase& database, AssetID source, const std::string& file, const cgltf_data& data, const std::vector<std::string>& meshNames, const std::vector<MeshInfo>& meshes)
                : m_settings(settings), m_database(database), m_source(source), m_file(file), m_data(data), m_meshNames(meshNames), m_meshes(meshes),
                  m_visited(data.nodes_count, false)
            {
            }

            SceneAsset Build()
            {
                SceneAsset scene;
                m_scene = &scene;

                // The same in each import, as the ids of the nodes are
                scene.Entities.Clear({ AssetID::FromName(m_source, "root") });
                const Entity top = scene.Entities.GetRoot();
                top.Emplace<NameComponent>(fs::path(m_file).stem().string());

                // The model's default scene, else its first, else all there is
                if (const cgltf_scene* root = m_data.scene ? m_data.scene : m_data.scenes_count ? &m_data.scenes[0] : nullptr)
                {
                    AddNodes(std::span<cgltf_node* const>(root->nodes, root->nodes_count), top, {});
                }
                else
                {
                    std::vector<cgltf_node*> roots;
                    for (cgltf_size i = 0; i < m_data.nodes_count; ++i)
                    {
                        if (!m_data.nodes[i].parent)
                            roots.push_back(&m_data.nodes[i]);
                    }

                    AddNodes(roots, top, {});
                }

                m_scene = nullptr;
                return scene;
            }

        private:
            // Siblings in the order they are in the file. The n-th of a name gets "[n]" for n above 1, so that ids are distinct.
            void AddNodes(std::span<cgltf_node* const> nodes, Entity parent, const std::string& parentPath)
            {
                std::unordered_map<std::string, int> seen;

                for (const cgltf_node* node : nodes)
                {
                    const size_t index = static_cast<size_t>(node - m_data.nodes);
                    if (m_visited[index])
                        continue;

                    m_visited[index] = true;

                    const std::string name = NodeName(*node, m_meshNames, m_data);
                    const int number = ++seen[name];

                    std::string path = EscapePathPart(name);
                    if (number > 1)
                        path += "[" + std::to_string(number) + "]";
                    if (!parentPath.empty())
                        path = parentPath + "/" + path;

                    // The id is the same for the same path, whatever order the file lists its nodes in
                    const EntityID id{ AssetID::FromName(m_source, "node:" + path) };
                    const Entity entity = m_scene->Entities.Create(name, id, parent);

                    glm::mat4 local;
                    cgltf_node_transform_local(node, glm::value_ptr(local));
                    entity.Patch<TransformComponent>([&](TransformComponent& transform) { transform.SetFromMatrix(local); });
                    AddRenderer(*node, entity);
                    AddNodes(std::span<cgltf_node* const>(node->children, node->children_count), entity, path);
                }
            }

            void AddRenderer(const cgltf_node& node, Entity entity)
            {
                if (!node.mesh)
                    return;

                const size_t mesh = cgltf_mesh_index(&m_data, node.mesh);
                if (!m_meshes[mesh].HasTriangles)
                    return;

                MeshRendererComponent renderer;
                renderer.MeshAsset = OutputId(m_settings.Meshes, m_database, m_source, m_meshNames[mesh]);

                for (const std::string& slot : m_meshes[mesh].Slots)
                    renderer.MaterialAssets.push_back(slot == kNoMaterialSlot ? MaterialID{} : OutputId(m_settings.Materials, m_database, m_source, slot));

                entity.Emplace<MeshRendererComponent>(std::move(renderer));
            }

            const GltfImporter& m_settings;
            const AssetDatabase& m_database;
            AssetID m_source;
            const std::string& m_file; // its path
            const cgltf_data& m_data;
            const std::vector<std::string>& m_meshNames;
            const std::vector<MeshInfo>& m_meshes;
            std::vector<bool> m_visited;
            SceneAsset* m_scene = nullptr;
        };
    }

    bool GltfImporter::Import(ImportSource& source, ImportOutputs& outputs) const
    {
        // Kept for the whole import, as a .glb's binary chunk is read in place
        const std::optional<std::string> file = source.Read();
        if (!file)
            return false;

        const std::string& name = source.Info().Path;

        cgltf_options options{};
        options.file = { ReadThroughSource, ReleaseRead, &source };

        const GltfData loaded = Load(*file, options, source);
        if (!loaded)
            return false;

        const cgltf_data& data = *loaded;
        const AssetDatabase& database = source.Database();
        const AssetID id = source.Info().Id;

        if (data.skins_count > 0)
            LOG_INFO("[GltfImporter] '{}': skinning isn't imported, so skinned meshes are in their bind pose", name);
        if (data.scenes_count > 1)
            LOG_INFO("[GltfImporter] '{}': it has {} scenes, and only {} is imported", name, data.scenes_count, data.scene ? "the default one" : "the first");

        // Every output's name, which its id comes from, is worked out from the file alone, so it is the same on every import
        UniqueNames names;
        std::vector<std::string> meshNames;
        std::vector<std::string> materialNames;

        for (cgltf_size i = 0; i < data.meshes_count; ++i)
            meshNames.push_back(names.Take(NameOf(data.meshes[i].name, "mesh", i)));
        for (cgltf_size i = 0; i < data.materials_count; ++i)
            materialNames.push_back(names.Take(NameOf(data.materials[i].name, "material", i)));

        std::vector<GltfMaterialPlan> plans;
        std::vector<EmbeddedImage> images(data.images_count);

        for (cgltf_size i = 0; i < data.materials_count; ++i)
        {
            plans.push_back(PlanGltfMaterial(data, data.materials[i], materialNames[i], name));

            for (const GltfTextureSlot& slot : plans.back().Slots)
            {
                const cgltf_image* image = slot.Texture->image;
                if (!image || !IsEmbedded(*image))
                    continue;

                EmbeddedImage& use = images[cgltf_image_index(&data, image)];
                (slot.Color ? use.UsedAsColor : use.UsedAsData) = true;
            }
        }

        for (cgltf_size i = 0; i < data.images_count; ++i)
        {
            EmbeddedImage& image = images[i];
            const std::string imageName = NameOf(data.images[i].name, "image", i);

            if (image.UsedAsColor)
                image.ColorName = names.Take(imageName);
            if (image.UsedAsData)
                image.DataName = names.Take(image.UsedAsColor ? imageName + " (linear)" : imageName);
        }

        // The geometry of every mesh, which is what takes the time
        std::vector<Mesh> meshes;
        bool cached = false;

        if (const std::optional<std::string> hit = source.FindCached(kGltfCacheKind, *file))
        {
            if (std::optional<std::vector<Mesh>> read = ReadMeshes(*hit, data.meshes_count))
            {
                meshes = std::move(*read);
                cached = true;
            }
        }

        if (!cached)
        {
            for (cgltf_size i = 0; i < data.meshes_count; ++i)
            {
                std::optional<Mesh> mesh = BuildMesh(data, data.meshes[i], materialNames, name, meshNames[i]);
                if (!mesh)
                    return false;

                meshes.push_back(std::move(*mesh));
            }

            // Before the materials, so that the textures they name are dependencies of this import and not of the entry: they
            // hold ids, which aren't in the files the entry is made from
            source.StoreCached(kGltfCacheKind, *file, source.Dependencies(), WriteMeshes(meshes));
        }

        std::vector<MeshInfo> meshInfos;
        for (cgltf_size i = 0; i < data.meshes_count; ++i)
        {
            // A mesh with nothing to draw has nothing to put on the GPU either, so it is left out and so are its renderers
            const bool hasTriangles = !meshes[i].Indices.empty();
            if (!hasTriangles)
                LOG_WARN("[GltfImporter] '{}': mesh '{}' has no triangles, so it is left out", name, meshNames[i]);

            meshInfos.push_back({ meshes[i].MaterialSlots, hasTriangles });
        }

        // The images that are in the file are decoded for the textures that are made of them
        for (cgltf_size i = 0; i < data.images_count; ++i)
        {
            EmbeddedImage& image = images[i];
            if (!image.UsedAsColor && !image.UsedAsData)
                continue;

            const std::string imageName = NameOf(data.images[i].name, "image", i);
            const std::optional<ImageBytes> bytes = ReadEmbedded(data.images[i], options, name, imageName);
            if (bytes)
                image.Decoded = DecodeCached(source, bytes->Bytes, false);
        }

        // The textures a material uses that are files of the project, by their path
        std::unordered_map<std::string, FoundTexture> found;
        const std::string folder = FolderOf(name);

        const auto resolve = [&](const GltfTextureSlot& slot, const std::string& materialName) -> TextureID
        {
            const cgltf_image* image = slot.Texture->image;
            if (!image)
            {
                LOG_WARN("[GltfImporter] '{}': material '{}' has a texture in {} that has no image, so it is left out", name, materialName, slot.Map);
                return {};
            }

            if (IsEmbedded(*image))
            {
                const EmbeddedImage& embedded = images[cgltf_image_index(&data, image)];
                const std::string& output = slot.Color ? embedded.ColorName : embedded.DataName;

                // A row is there whatever the image does
                if (const auto row = Textures.find(output); row != Textures.end())
                    return row->second;

                return embedded.Decoded ? OutputId(Textures, database, id, output) : TextureID{};
            }

            if (!image->uri || std::strstr(image->uri, "://"))
            {
                LOG_WARN("[GltfImporter] '{}': material '{}' has a texture in {} that isn't a file, so it is left out", name, materialName, slot.Map);
                return {};
            }

            std::string uri = image->uri;
            uri.resize(cgltf_decode_uri(uri.data()));
            const std::string path = fs::path(folder + uri).lexically_normal().generic_string();

            auto texture = found.find(path);
            if (texture == found.end())
                texture = found.emplace(path, FindTexture(path, materialName, source)).first;

            // Data in a texture that is sRGB comes out wrong, which only its own import settings can say
            if (texture->second.Id && !slot.Color && IsSrgb(texture->second.Meta))
                LOG_WARN("[GltfImporter] '{}': material '{}' uses texture '{}' for {}, which holds data, but it is sRGB. Turn sRGB off in its import settings.", name, materialName, path, slot.Map);

            return texture->second.Id;
        };

        const GltfShaders shaders = GltfShaders::Of(database);

        // The meshes, the materials and then the textures, in the order of the file
        for (cgltf_size i = 0; i < data.meshes_count; ++i)
        {
            if (meshInfos[i].HasTriangles)
                outputs.Sub(meshNames[i], std::move(meshes[i]));
        }

        for (cgltf_size i = 0; i < data.materials_count; ++i)
        {
            GltfMaterialTextures textures;
            for (const GltfTextureSlot& slot : plans[i].Slots)
            {
                if (const TextureID texture = resolve(slot, materialNames[i]))
                    textures[slot.Map] = texture;
            }

            outputs.Sub(materialNames[i], MaterialFromGltf(data.materials[i], plans[i], textures, shaders));
        }

        size_t textureCount = 0;

        for (EmbeddedImage& image : images)
        {
            if (!image.Decoded)
                continue;

            for (const auto& [output, srgb] : { std::pair(&image.ColorName, true), std::pair(&image.DataName, false) })
            {
                if (output->empty())
                    continue;

                Texture texture = *image.Decoded;
                texture.Srgb = srgb;
                texture.Mips = true;

                outputs.Sub(*output, std::move(texture));
                ++textureCount;
            }
        }

        outputs.Main(SceneBuilder(*this, database, id, name, data, meshNames, meshInfos).Build());

        LOG_INFO("[GltfImporter] '{}': {} nodes, {} meshes, {} materials, {} textures", name, data.nodes_count, data.meshes_count, data.materials_count, textureCount);
        return true;
    }

    void Describe(ImporterBuilder<GltfImporter>& importer)
    {
        importer.Named("GltfImporter", "glTF Importer")
            .Files({ ".gltf", ".glb" })
            .Produces<SceneAsset>()
            .SubAssets("meshes", &GltfImporter::Meshes)
            .SubAssets("materials", &GltfImporter::Materials)
            .SubAssets("textures", &GltfImporter::Textures);
    }
}
