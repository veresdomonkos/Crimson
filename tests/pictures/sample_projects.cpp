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
        // Flat triangles, given as corners counter-clockwise from the side that shows
        std::string Obj(std::initializer_list<std::array<glm::vec3, 3>> triangles)
        {
            std::string positions, normals, faces;
            int corner = 0, face = 0;

            for (const std::array<glm::vec3, 3>& triangle : triangles)
            {
                const glm::vec3 normal = glm::normalize(glm::cross(triangle[1] - triangle[0], triangle[2] - triangle[0]));
                normals += std::format("vn {} {} {}\n", normal.x, normal.y, normal.z);
                ++face;

                faces += "f";
                for (const glm::vec3& position : triangle)
                {
                    positions += std::format("v {} {} {}\n", position.x, position.y, position.z);
                    faces += std::format(" {}//{}", ++corner, face);
                }
                faces += "\n";
            }

            return positions + normals + faces;
        }

        std::string Pyramid()
        {
            constexpr glm::vec3 a{ -0.7f, 0.0f, 0.7f }, b{ 0.7f, 0.0f, 0.7f }, c{ 0.7f, 0.0f, -0.7f }, d{ -0.7f, 0.0f, -0.7f }, top{ 0.0f, 1.4f, 0.0f };
            return Obj({ { a, b, top }, { b, c, top }, { c, d, top }, { d, a, top } });
        }

        // In the bunny's place, which is in Git LFS
        std::string Bunny()
        {
            constexpr glm::vec3 left{ -1.0f, 1.0f, 0.0f }, right{ 1.0f, 1.0f, 0.0f }, front{ 0.0f, 1.0f, 0.8f }, back{ 0.0f, 1.0f, -0.8f };
            constexpr glm::vec3 top{ 0.0f, 2.4f, 0.0f }, bottom{ 0.0f, 0.0f, 0.0f };
            return Obj({ { front, right, top }, { right, back, top }, { back, left, top }, { left, front, top },
                { right, front, bottom }, { back, right, bottom }, { left, back, bottom }, { front, left, bottom } });
        }

        std::string Material(std::string_view color, float metallic)
        {
            return std::format(R"({{ "shader": "engine/shaders/S_Lit.hlsl", "floats": {{ "Roughness": 0.35, "Metallic": {} }}, "vectors": {{ "Color": [{}, 1.0] }} }})",
                metallic, color);
        }

        void MakeMockup(const fs::path& root)
        {
            const fs::path assets = root / "assets";

            Write(root / Project::kFileName, R"({ "name": "demo", "version": 1, "settings": { "mainScene": "scenes/demo.scene",
    "input": { "maps": [
        { "id": "a0000000-0000-4000-8000-000000000001", "name": "Player", "onAtStart": true, "actions": [ { "id": "a0000000-0000-4000-8000-000000000011", "name": "Move", "kind": "direction", "keyboardMouse": [ { "control": "keyboard/w", "part": "up" }, { "control": "keyboard/a", "part": "left" }, { "control": "keyboard/s", "part": "down" }, { "control": "keyboard/d", "part": "right" } ], "gamepad": [ { "control": "gamepad/leftStick" } ] },
            { "id": "a0000000-0000-4000-8000-000000000012", "name": "Look", "kind": "motion", "keyboardMouse": [ { "control": "mouse/move" } ], "gamepad": [ { "control": "gamepad/rightStick" } ] },
            { "id": "a0000000-0000-4000-8000-000000000013", "name": "Jump", "kind": "button", "keyboardMouse": [ { "control": "keyboard/space" } ], "gamepad": [ { "control": "gamepad/south" } ] },
            { "id": "a0000000-0000-4000-8000-000000000014", "name": "Grab", "kind": "button", "keyboardMouse": [ { "control": "mouse/left" } ], "gamepad": [ { "control": "gamepad/rightTrigger" } ] },
            { "id": "a0000000-0000-4000-8000-000000000015", "name": "Sprint", "kind": "button", "keyboardMouse": [ { "control": "keyboard/leftShift" }, { "control": "keyboard/w" } ], "gamepad": [  ] } ] },
        { "id": "a0000000-0000-4000-8000-000000000002", "name": "Menu", "onAtStart": false, "actions": [ { "id": "a0000000-0000-4000-8000-000000000021", "name": "Back", "kind": "button", "keyboardMouse": [ { "control": "keyboard/escape" } ], "gamepad": [ { "control": "gamepad/east" } ] } ] }
    ] },
    "physics": { "gravity": [0, -9.81, 0], "layers": [ { "id": "392e5c83-0c92-4cd4-be00-bc8d34a55b5e", "name": "Default" }, { "id": "236e33b7-f906-4f36-add3-cf574e75d42e", "name": "Player" }, { "id": "a0000000-0000-4000-8000-000000000033", "name": "Triggers" }, { "id": "a0000000-0000-4000-8000-000000000034", "name": "Enemies" }, { "id": "a0000000-0000-4000-8000-000000000035", "name": "Props" }, { "id": "a0000000-0000-4000-8000-000000000036", "name": "Doors" } ], "ignored": [ [ "a0000000-0000-4000-8000-000000000033", "a0000000-0000-4000-8000-000000000033" ], [ "a0000000-0000-4000-8000-000000000034", "a0000000-0000-4000-8000-000000000034" ], [ "a0000000-0000-4000-8000-000000000035", "a0000000-0000-4000-8000-000000000036" ], [ "a0000000-0000-4000-8000-000000000033", "a0000000-0000-4000-8000-000000000035" ] ] }
} })");

            Write(assets / "materials/glass.mat", Material("0.5, 0.7, 0.77", 0.0f));
            Write(assets / "materials/grass.mat", Material("0.33, 0.48, 0.2", 0.0f));
            Write(assets / "materials/metal.mat", Material("0.55, 0.58, 0.61", 1.0f));
            Write(assets / "materials/S_DebugNormals.mat", Material("0.5, 0.5, 1.0", 0.0f));
            Write(assets / "materials/wet_stone_floor_of_the_courtyard_02.mat", Material("0.3, 0.3, 0.35", 0.0f));

            Write(assets / "props/textures/bricks.bmp", gltf::MakeBmp(123, 74, 60));
            Write(assets / "props/house.glb", House());
            Write(assets / "props/stanford-bunny.obj", Bunny());
            Write(assets / "props/pyramid.obj", Pyramid());
            Write(assets / "props/bunny.mat", Material("1.0, 0.78, 0.34", 1.0f));
            Write(assets / "props/floor.mat", Material("0.4, 0.4, 0.4", 0.0f));
            Write(assets / "props/pyramid.mat", Material("0.8, 0.2, 0.2", 0.0f));

            Write(assets / "scenes/player.scene", R"({ "version": 1, "entities": [] })");
            Write(assets / "scenes/metro_station_entrance.scene", R"({ "version": 1, "entities": [] })");
            Write(assets / "scenes/demo.scene", R"({ "version": 1, "entities": [
    { "name": "Floor", "position": [0, -0.5, 0], "scale": [20, 1, 20], "meshRenderer": { "mesh": "engine/meshes/SM_Plane.obj", "materials": [ "props/floor.mat" ] } },
    { "name": "Pyramid", "position": [-1.5, -0.5, -2], "meshRenderer": { "mesh": "props/pyramid.obj", "materials": [ "props/pyramid.mat" ] } },
    { "name": "Bunny", "position": [1.2, 0, -0.5], "rotation": [0, 35, 0], "meshRenderer": { "mesh": "props/stanford-bunny.obj", "materials": [ "props/bunny.mat" ] }, "collider": { "shape": { "type": "box", "size": [0.8, 1.1, 0.6] } } },
    { "name": "House", "position": [4, -0.5, -3], "rotation": [0, -20, 0], "meshRenderer": { "mesh": "props/house.glb#house", "materials": [ "props/house.glb#Walls", "props/house.glb#Roof", "props/house.glb#Door" ] } },
    { "name": "Player", "position": [0, 1, 4], "instance": "scenes/player.scene" },
    { "name": "Camera", "position": [0, 2, 8], "rotation": [-12, 0, 0], "camera": {} },
    { "name": "Trigger", "position": [3, 1, 0], "trigger": { "shape": { "type": "box", "size": [2, 2, 2] } } },
    { "name": "Spawn Point", "position": [-12504.436, 0, 23.4355], "rotation": [0, 35, -179.6] },
    { "name": "Lights", "children": [
        { "name": "Sun", "position": [0, 10, 0], "rotation": [-50, 30, 0], "light": { "type": "directional", "color": [1.0, 0.9, 0.72], "intensity": 1.5 } },
        { "name": "Orange Point", "position": [2, 2, 1], "light": { "type": "point", "color": [1.0, 0.32, 0.07], "intensity": 12.0, "range": 16.0 } },
        { "name": "Blue Spot", "position": [-2, 4, 3], "rotation": [-50, 0, 0], "light": { "type": "spot", "color": [0.1, 0.27, 1.0], "intensity": 25.0, "range": 16.0 } }
    ] }
] })");
        }
    }

    static fs::path s_docsProject;

    void SetDocsProject(const fs::path& project) { s_docsProject = fs::absolute(project / "").parent_path(); }

    fs::path MakeProject(Sample sample, const fs::path& parent)
    {
        const std::string name = sample == Sample::Docs ? s_docsProject.filename().string() : sample == Sample::Mockup ? "demo" : "Models";
        const fs::path root = parent / name;

        switch (sample)
        {
            case Sample::Docs:
            {
                // Only these, as the project may have been opened in an editor, which keeps more beside them
                fs::create_directories(root);
                fs::copy(s_docsProject / "assets", root / "assets", fs::copy_options::recursive);
                fs::copy_file(s_docsProject / Project::kFileName, root / Project::kFileName);
                break;
            }
            case Sample::Mockup:
            {
                MakeMockup(root);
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
