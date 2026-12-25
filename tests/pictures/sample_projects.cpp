#include "pictures/sample_projects.hpp"

#include <array>
#include <format>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <crimson/scene/project/project.hpp>

#include "support/gltf_files.hpp"

namespace fs = std::filesystem;

namespace crimson::pictures
{
    namespace gltf = tests::gltf;

    namespace
    {
        using Corners = std::array<glm::vec3, 4>; // counter-clockwise, seen from the side that shows

        void Write(const fs::path& file, std::string_view contents)
        {
            fs::create_directories(file.parent_path());

            std::ofstream stream(file, std::ios::binary);
            stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
            if (!stream)
                throw std::runtime_error(std::format("Can't write {}", file.string()));
        }

        void AddPrimitive(gltf::Model& model, std::initializer_list<Corners> faces, int material)
        {
            constexpr int kFloat = 5126, kUnsignedShort = 5123;

            std::string positions, normals, uvs, indices;
            uint16_t count = 0;

            for (const Corners& face : faces)
            {
                const glm::vec3 normal = glm::normalize(glm::cross(face[1] - face[0], face[2] - face[0]));
                constexpr std::array<std::array<float, 2>, 4> kUvs = { { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } };

                for (const int corner : { 0, 1, 2, 0, 2, 3 })
                {
                    gltf::AppendFloats(positions, { face[corner].x, face[corner].y, face[corner].z });
                    gltf::AppendFloats(normals, { normal.x, normal.y, normal.z });
                    gltf::AppendFloats(uvs, { kUvs[corner][0], kUvs[corner][1] });
                    indices.append(reinterpret_cast<const char*>(&count), sizeof(count));
                    ++count;
                }
            }

            const auto accessor = [&](const std::string& bytes, int componentType, std::string_view type)
            {
                return gltf::AddAccessor(model, gltf::AddView(model, bytes), componentType, count, type);
            };

            model.Json["meshes"][0]["primitives"].push_back({
                { "attributes", { { "POSITION", accessor(positions, kFloat, "VEC3") }, { "NORMAL", accessor(normals, kFloat, "VEC3") }, { "TEXCOORD_0", accessor(uvs, kFloat, "VEC2") } } },
                { "indices", accessor(indices, kUnsignedShort, "SCALAR") },
                { "material", material }
            });
        }

        // Walls, a roof and a door, each with a material of its own, and the door's with a texture
        std::string House()
        {
            gltf::Model model = gltf::Triangle();
            model.Json["meshes"] = nlohmann::json::array({ { { "name", "house" }, { "primitives", nlohmann::json::array() } } });

            const int wood = gltf::AddTexture(model, gltf::MakeBmp(120, 70, 35), "wood");
            const auto material = [](const char* name, std::array<float, 4> color)
            {
                return nlohmann::json{ { "name", name }, { "pbrMetallicRoughness", { { "baseColorFactor", color }, { "metallicFactor", 0.0 } } } };
            };

            model.Json["materials"] = { material("Walls", { 0.8f, 0.7f, 0.5f, 1.0f }), material("Roof", { 0.55f, 0.1f, 0.08f, 1.0f }), material("Door", { 1.0f, 1.0f, 1.0f, 1.0f }) };
            model.Json["materials"][2]["pbrMetallicRoughness"]["baseColorTexture"] = { { "index", wood } };

            constexpr float x = 1.2f, z = 0.9f, eaves = 1.4f, ridge = 2.3f;

            AddPrimitive(model, {
                Corners{ { { -x, 0, z }, { x, 0, z }, { x, eaves, z }, { -x, eaves, z } } },
                Corners{ { { x, 0, z }, { x, 0, -z }, { x, eaves, -z }, { x, eaves, z } } },
                Corners{ { { x, 0, -z }, { -x, 0, -z }, { -x, eaves, -z }, { x, eaves, -z } } },
                Corners{ { { -x, 0, -z }, { -x, 0, z }, { -x, eaves, z }, { -x, eaves, -z } } },
                // The gables, each with its two top corners at the ridge
                Corners{ { { x, eaves, z }, { x, eaves, -z }, { x, ridge, 0 }, { x, ridge, 0 } } },
                Corners{ { { -x, eaves, -z }, { -x, eaves, z }, { -x, ridge, 0 }, { -x, ridge, 0 } } }
            }, 0);

            AddPrimitive(model, {
                Corners{ { { -x, eaves, z }, { x, eaves, z }, { x, ridge, 0 }, { -x, ridge, 0 } } },
                Corners{ { { x, eaves, -z }, { -x, eaves, -z }, { -x, ridge, 0 }, { x, ridge, 0 } } }
            }, 1);

            AddPrimitive(model, { Corners{ { { -0.3f, 0, z + 0.01f }, { 0.3f, 0, z + 0.01f }, { 0.3f, 0.9f, z + 0.01f }, { -0.3f, 0.9f, z + 0.01f } } } }, 2);

            gltf::AddNode(model, { { "name", "house" }, { "mesh", 0 } });
            return gltf::Glb(model);
        }

        void MakeModels(const fs::path& root)
        {
            Write(root / "assets/meshes/house.glb", House());
            Write(root / "assets/materials/brick.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "floats": { "Roughness": 0.35, "Metallic": 1.0 }, "vectors": { "Color": [1.0, 0.45, 0.25, 1.0] } })");
            Write(root / "assets/scenes/main.scene", R"({ "version": 1, "entities": [
    { "name": "House", "rotation": [0, -35, 0], "scale": [1.6, 1.6, 1.6], "meshRenderer": { "mesh": "meshes/house.glb#house", "materials": [ "meshes/house.glb#Walls", "meshes/house.glb#Roof", "meshes/house.glb#Door" ] } },
    { "name": "Missing Mesh", "meshRenderer": { "mesh": { "guid": "5d0c4b1e-7a7b-4f57-9d0e-1c6f2a3b4c5d", "path": "meshes/shed.obj" } } },
    { "name": "Empty Renderer", "meshRenderer": {} },
    { "name": "Floor", "meshRenderer": { "mesh": "engine/meshes/SM_Plane.obj" } },
    { "name": "Ball", "position": [-3.5, 0.75, 1.0], "scale": [1.5, 1.5, 1.5], "meshRenderer": { "mesh": "engine/meshes/SM_Sphere.obj", "materials": [ "materials/brick.mat" ] } },
    { "name": "Lamp", "position": [-2.0, 4.0, 3.0], "rotation": [-50, 0, 0], "light": { "type": "spot", "color": [0.2, 0.5, 1.0], "intensity": 25.0, "range": 16.0 } },
    { "name": "Sun", "rotation": [-50, 30, 0], "light": { "type": "directional", "intensity": 1.5 } }
] })");
        }
    }

    fs::path MakeProject(Sample sample, const fs::path& parent)
    {
        const char* name = sample == Sample::Demo ? "Demo" : "Models";
        const fs::path root = parent / name;

        switch (sample)
        {
            case Sample::Demo:
            {
                // Only these, as the sample may have been opened in an editor, which keeps more beside them
                const fs::path demo = fs::path(CRIMSON_SOURCE_DIR) / "samples/Demo";
                fs::create_directories(root);
                fs::copy(demo / "assets", root / "assets", fs::copy_options::recursive);
                fs::copy_file(demo / Project::kFileName, root / Project::kFileName);
                break;
            }
            case Sample::Models:
            {
                if (const auto created = Project::Create(parent, name); !created)
                    throw std::runtime_error(created.error());

                MakeModels(root);
                break;
            }
        }

        return root;
    }
}
