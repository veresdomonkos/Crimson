#pragma once
#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace crimson::tests::gltf
{
    // A glTF model as the JSON of its file, and the data its accessors and images read, which a .glb holds as its binary chunk
    struct Model
    {
        nlohmann::json Json;
        std::string Bin;
    };

    inline void AppendLittleEndian(std::string& bytes, uint32_t value)
    {
        for (int shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<char>((value >> shift) & 0xFF));
    }

    inline void AppendFloats(std::string& bytes, std::initializer_list<float> values)
    {
        for (const float value : values)
            bytes.append(reinterpret_cast<const char*>(&value), sizeof(value));
    }

    // A 1x1 BMP of one color, which the importers decode
    inline std::string MakeBmp(unsigned char red = 0, unsigned char green = 0, unsigned char blue = 255)
    {
        const std::array<unsigned char, 58> bytes = {
            'B', 'M', 58, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
            40, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0, 4, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            blue, green, red, 0
        };

        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }

    // The model's data after bytes, which is as long as it is for the next to start where a vec4 can
    inline int AddView(Model& model, std::string_view bytes)
    {
        while (model.Bin.size() % 4 != 0)
            model.Bin.push_back('\0');

        const int view = static_cast<int>(model.Json["bufferViews"].size());
        model.Json["bufferViews"].push_back({ { "buffer", 0 }, { "byteOffset", model.Bin.size() }, { "byteLength", bytes.size() } });

        model.Bin.append(bytes);
        model.Json["buffers"][0]["byteLength"] = model.Bin.size();
        return view;
    }

    inline int AddAccessor(Model& model, int view, int componentType, size_t count, std::string_view type)
    {
        const int accessor = static_cast<int>(model.Json["accessors"].size());
        model.Json["accessors"].push_back({ { "bufferView", view }, { "componentType", componentType }, { "count", count }, { "type", type } });
        return accessor;
    }

    // An image of the model's own, in the data of its file, used by a new texture. Its index is the texture's too.
    inline int AddTexture(Model& model, std::string_view image, std::string_view name = {})
    {
        const int view = AddView(model, image);
        nlohmann::json entry = { { "bufferView", view }, { "mimeType", "image/bmp" } };
        if (!name.empty())
            entry["name"] = name;

        model.Json["images"].push_back(entry);

        const int texture = static_cast<int>(model.Json["textures"].size());
        model.Json["textures"].push_back({ { "source", model.Json["images"].size() - 1 } });
        return texture;
    }

    // A model of one triangle, named "tri", with its normals and UVs, and one scene with no nodes. Its accessors are 0 for
    // POSITION, 1 for NORMAL, 2 for TEXCOORD_0 and 3 for the indices, which the mesh's one primitive has.
    inline Model Triangle()
    {
        Model model;
        model.Json = { { "asset", { { "version", "2.0" } } }, { "scene", 0 }, { "scenes", nlohmann::json::array({ { { "nodes", nlohmann::json::array() } } }) },
                       { "buffers", nlohmann::json::array({ { { "byteLength", 0 } } }) }, { "bufferViews", nlohmann::json::array() }, { "accessors", nlohmann::json::array() } };

        std::string positions, normals, uvs, indices;
        AppendFloats(positions, { 0, 0, 0, 1, 0, 0, 0, 1, 0 });
        AppendFloats(normals, { 0, 0, 1, 0, 0, 1, 0, 0, 1 });
        AppendFloats(uvs, { 0, 0, 1, 0, 0, 1 });

        for (const uint16_t index : { 0, 1, 2 })
            indices.append(reinterpret_cast<const char*>(&index), sizeof(index));

        constexpr int kFloat = 5126, kUnsignedShort = 5123;
        AddAccessor(model, AddView(model, positions), kFloat, 3, "VEC3");
        AddAccessor(model, AddView(model, normals), kFloat, 3, "VEC3");
        AddAccessor(model, AddView(model, uvs), kFloat, 3, "VEC2");
        AddAccessor(model, AddView(model, indices), kUnsignedShort, 3, "SCALAR");

        model.Json["meshes"] = nlohmann::json::array({ { { "name", "tri" }, { "primitives", nlohmann::json::array({ { { "attributes", { { "POSITION", 0 }, { "NORMAL", 1 }, { "TEXCOORD_0", 2 } } }, { "indices", 3 } } }) } } });
        return model;
    }

    // A node of the first scene, under a parent or at the top, which is the index it has
    inline int AddNode(Model& model, nlohmann::json node, int parent = -1)
    {
        const int index = static_cast<int>(model.Json["nodes"].size());
        model.Json["nodes"].push_back(std::move(node));

        if (parent < 0)
        {
            model.Json["scenes"][0]["nodes"].push_back(index);
        }
        else
        {
            model.Json["nodes"][parent]["children"].push_back(index);
        }

        return index;
    }

    // Gives the model's first mesh the materials, one primitive for each of the indices into them, and -1 for none
    inline void UseMaterials(Model& model, std::initializer_list<int> materialOfPrimitive)
    {
        const nlohmann::json primitive = model.Json["meshes"][0]["primitives"][0];
        model.Json["meshes"][0]["primitives"] = nlohmann::json::array();

        for (const int material : materialOfPrimitive)
        {
            nlohmann::json entry = primitive;
            if (material >= 0)
                entry["material"] = material;

            model.Json["meshes"][0]["primitives"].push_back(entry);
        }
    }

    // The file of a .glb: the JSON, then the binary data, each padded to 4 bytes
    inline std::string Glb(const Model& model)
    {
        std::string json = model.Json.dump();
        while (json.size() % 4 != 0)
            json.push_back(' ');

        std::string bin = model.Bin;
        while (bin.size() % 4 != 0)
            bin.push_back('\0');

        std::string file;
        file.append("glTF");
        AppendLittleEndian(file, 2);
        AppendLittleEndian(file, static_cast<uint32_t>(12 + 8 + json.size() + (bin.empty() ? 0 : 8 + bin.size())));

        AppendLittleEndian(file, static_cast<uint32_t>(json.size()));
        file.append("JSON");
        file.append(json);

        if (!bin.empty())
        {
            AppendLittleEndian(file, static_cast<uint32_t>(bin.size()));
            file.append("BIN\0", 4);
            file.append(bin);
        }

        return file;
    }

    // The standard base64 of bytes, with the padding
    inline std::string Base64(std::string_view bytes)
    {
        constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

        std::string text;
        for (size_t i = 0; i < bytes.size(); i += 3)
        {
            const uint32_t chunk = (static_cast<uint8_t>(bytes[i]) << 16)
                                 | (i + 1 < bytes.size() ? static_cast<uint8_t>(bytes[i + 1]) << 8 : 0)
                                 | (i + 2 < bytes.size() ? static_cast<uint8_t>(bytes[i + 2]) : 0);

            text.push_back(kDigits[(chunk >> 18) & 63]);
            text.push_back(kDigits[(chunk >> 12) & 63]);
            text.push_back(i + 1 < bytes.size() ? kDigits[(chunk >> 6) & 63] : '=');
            text.push_back(i + 2 < bytes.size() ? kDigits[chunk & 63] : '=');
        }

        return text;
    }

    // The file of a .gltf, with its data in the file as a base64 URI
    inline std::string Gltf(Model model)
    {
        model.Json["buffers"][0]["uri"] = "data:application/octet-stream;base64," + Base64(model.Bin);
        return model.Json.dump(2);
    }

    // The file of a .gltf with its data in a file of its own, which is model.Bin for the test to write
    inline std::string GltfWithBin(Model model, std::string_view binUri)
    {
        model.Json["buffers"][0]["uri"] = binUri;
        return model.Json.dump(2);
    }
}
