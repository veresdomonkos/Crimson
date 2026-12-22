#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <span>
#include <unordered_map>
#include <vector>

#include "crimson/core/log.hpp"

#include "crimson/renderer/frame_recorder.hpp"
#include "crimson/renderer/material_properties.hpp"
#include "crimson/renderer/property_id.hpp"
#include "crimson/renderer/property_warnings.hpp"
#include "crimson/renderer/resource_handles.hpp"
#include "crimson/renderer/shader_interface.hpp"

// What a draw's MaterialProperties change of its material, written once for both backends. A backend only allocates, writes
// and binds. A name the shader doesn't have is skipped without a message, as one per draw would repeat every frame. A typed value
// of another type than its property is a programming error in engine code: it is skipped, and WarnMistypedValues says so once
// for each property of a shader, through warnings its caller keeps.
namespace crimson
{
    // The textures a material has set, by the id of their slot. A slot that isn't in it shows the backend's default texture.
    using MaterialTextures = std::unordered_map<PropertyId, TextureHandle, PropertyIdHash>;

    // The values of another type than their property that were warned about, by shader
    using ShaderPropertyWarnings = PropertyWarnings<ShaderHandle, HandleHash<ShaderTag>>;

    // What a frame's draws with properties need, counted before any is recorded, so a backend sizes its pool and buffer once
    struct MaterialPropertiesBudget
    {
        uint32_t Draws = 0;
        uint32_t Textures = 0;
        std::size_t BlockBytes = 0;
    };

    // The property of the shader that a value entry writes, or none for a texture entry, a name the shader does not have or a
    // value of another type than the property's
    [[nodiscard]] inline const ShaderPropertyInfo* FindWritableProperty(const MaterialPropertyEntry& entry, const ShaderInterface& shader)
    {
        if (entry.Size == 0)
            return nullptr;

        const auto property = shader.Properties.find(entry.Id);

        if (property == shader.Properties.end())
            return nullptr;

        if (entry.Type != property->second.Type)
            return nullptr;

        return &property->second;
    }

    // Warns about each value of the entries that has another type than its property, which FindWritableProperty skips, once
    // for each property of the shader
    inline void WarnMistypedValues(std::span<const MaterialPropertyEntry> entries, ShaderHandle handle, const ShaderInterface& shader, ShaderPropertyWarnings& warnings)
    {
        for (const MaterialPropertyEntry& entry : entries)
        {
            if (entry.Size == 0)
                continue;

            const auto property = shader.Properties.find(entry.Id);

            if (property != shader.Properties.end() && entry.Type != property->second.Type && warnings.First(handle, entry.Id))
                LOG_WARN("[Material] '{}' is {} in the shader but was set as {}, so the value is skipped", property->second.Name, shader_data::Name(property->second.Type), shader_data::Name(entry.Type));
        }
    }

    // Writes a value of the property's type into the block, where the block has it: a vector as it is, and a matrix with
    // the stride and the order of the block. The bytes are tight, in glm's layout, which stores a matrix column by column.
    inline void WriteShaderValue(std::span<std::byte> block, const ShaderPropertyInfo& property, std::span<const std::byte> tight)
    {
        assert(tight.size() == shader_data::Size(property.Type));

        if (!shader_data::IsMatrix(property.Type))
        {
            std::memcpy(block.data() + property.Offset, tight.data(), tight.size());
            return;
        }

        const uint32_t rows = shader_data::Rows(property.Type);
        const uint32_t columns = shader_data::Columns(property.Type);

        for (uint32_t row = 0; row < rows; ++row)
        {
            for (uint32_t column = 0; column < columns; ++column)
            {
                const std::size_t to = property.Offset + (property.RowMajor ? row * property.MatrixStride + column * 4 : column * property.MatrixStride + row * 4);
                std::memcpy(block.data() + to, tight.data() + (column * rows + row) * 4, 4);
            }
        }
    }

    // The tight bytes of a value of the property's type, from numbers as an asset has them. Component i is numbers[i], else
    // fallback[i], else 0, and extra numbers are dropped. A matrix is listed row by row, as HLSL reads it. An int or a uint is
    // rounded.
    [[nodiscard]] inline std::vector<std::byte> MaterialValueBytes(const ShaderPropertyInfo& property, std::span<const float> numbers, std::span<const float> fallback)
    {
        const ShaderDataType type = property.Type;
        const uint32_t count = shader_data::ComponentCount(type);
        const uint32_t rows = shader_data::IsMatrix(type) ? shader_data::Rows(type) : count;
        const uint32_t columns = shader_data::IsMatrix(type) ? shader_data::Columns(type) : 1;

        std::vector<std::byte> bytes(count * 4);

        for (uint32_t row = 0; row < rows; ++row)
        {
            for (uint32_t column = 0; column < columns; ++column)
            {
                const uint32_t source = shader_data::IsMatrix(type) ? row * columns + column : row;
                const float number = source < numbers.size() ? numbers[source] : source < fallback.size() ? fallback[source] : 0.0f;
                std::byte* to = bytes.data() + (column * rows + row) * 4;

                switch (shader_data::Scalar(type))
                {
                    case ShaderScalar::Float:
                        std::memcpy(to, &number, 4);
                        break;
                    case ShaderScalar::Int:
                    {
                        const auto value = static_cast<int32_t>(std::round(std::clamp(number, -2147483648.0f, 2147483520.0f)));
                        std::memcpy(to, &value, 4);
                        break;
                    }
                    case ShaderScalar::UInt:
                    {
                        const auto value = static_cast<uint32_t>(std::round(std::clamp(number, 0.0f, 4294967040.0f)));
                        std::memcpy(to, &value, 4);
                        break;
                    }
                }
            }
        }

        return bytes;
    }

    // Whether the properties write a value into the shader's block. When they don't, the draw reads its material's own block.
    [[nodiscard]] inline bool SetsValues(std::span<const MaterialPropertyEntry> entries, const ShaderInterface& shader)
    {
        if (shader.MaterialBlockSize == 0)
            return false;

        for (const MaterialPropertyEntry& entry : entries)
        {
            if (FindWritableProperty(entry, shader))
                return true;
        }

        return false;
    }

    // Copies the material's block, then writes each value of the entries over the property it names. The block and the
    // material's bytes are the shader's MaterialBlockSize.
    inline void WriteMaterialBlock(std::span<std::byte> block, std::span<const std::byte> material, const ShaderInterface& shader,
                                   std::span<const MaterialPropertyEntry> entries, std::span<const std::byte> values)
    {
        assert(block.size() == material.size());
        std::memcpy(block.data(), material.data(), std::min(block.size(), material.size()));

        for (const MaterialPropertyEntry& entry : entries)
        {
            if (const ShaderPropertyInfo* property = FindWritableProperty(entry, shader))
                WriteShaderValue(block, *property, values.subspan(entry.Offset, entry.Size));
        }
    }

    // The block of a material: what the shader declares as defaults, with the values over them. A property the values leave
    // out stays at its default, which is what makes a material update whole. A name the shader doesn't have, or a value of
    // another type, is skipped like it is for a draw.
    [[nodiscard]] inline std::vector<std::byte> MaterialBlock(const ShaderInterface& shader, const MaterialProperties& values)
    {
        std::vector<std::byte> defaults(shader.MaterialBlockSize);

        for (const auto& [id, property] : shader.Properties)
        {
            if (!property.Default.empty())
                WriteShaderValue(defaults, property, MaterialValueBytes(property, property.Default, {}));
        }

        std::vector<std::byte> block(shader.MaterialBlockSize);
        WriteMaterialBlock(block, defaults, shader, values.Entries(), values.Bytes());
        return block;
    }

    // The textures of a material's values that are slots of its shader
    [[nodiscard]] inline MaterialTextures MaterialTexturesOf(const ShaderInterface& shader, const MaterialProperties& values)
    {
        MaterialTextures textures;

        for (const MaterialPropertyEntry& entry : values.Entries())
        {
            if (entry.Size == 0 && entry.Texture && shader.Textures.contains(entry.Id))
                textures.insert_or_assign(entry.Id, entry.Texture);
        }

        return textures;
    }

    // The texture a draw has in a slot: the one its properties set, else the material's, else none, which the backend's default
    // texture stands in for
    [[nodiscard]] inline TextureHandle DrawTexture(PropertyId slot, const MaterialTextures& material, std::span<const MaterialPropertyEntry> entries)
    {
        for (const MaterialPropertyEntry& entry : entries)
        {
            if (entry.Size == 0 && entry.Id == slot)
                return entry.Texture;
        }

        const auto found = material.find(slot);
        return found != material.end() ? found->second : TextureHandle{};
    }

    // Counts the draws of every pass that have properties, the texture slots of their shaders, and the block bytes of those
    // that write values, each block rounded up to blockAlignment. ResourceManager gives GetMaterial(handle).Shader and
    // GetShaderInterface(shader), like the resource managers of the backends.
    template <typename ResourceManager>
    MaterialPropertiesBudget CountMaterialProperties(const FramePacket& packet, const ResourceManager& resources, std::size_t blockAlignment)
    {
        blockAlignment = std::max<std::size_t>(blockAlignment, 1);
        MaterialPropertiesBudget budget;

        for (const PassRecord& pass : packet.GetPasses())
        {
            for (const DrawItem& draw : pass.GetDraws())
            {
                if (!draw.Properties)
                    continue;

                const ShaderInterface& shader = resources.GetShaderInterface(resources.GetMaterial(draw.Material).Shader);

                ++budget.Draws;
                budget.Textures += static_cast<uint32_t>(shader.Textures.size());

                if (SetsValues(packet.GetPropertyEntries(draw.Properties), shader))
                    budget.BlockBytes += (shader.MaterialBlockSize + blockAlignment - 1) / blockAlignment * blockAlignment;
            }
        }

        return budget;
    }
}
