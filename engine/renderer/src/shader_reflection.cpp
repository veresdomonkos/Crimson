#include "crimson/renderer/shader_reflection.hpp"

#include <optional>
#include <span>
#include <vector>

#include <spirv_reflect.h>

#include "crimson/core/log.hpp"
#include "crimson/renderer/frame_gpu_data.hpp"

namespace crimson
{
    namespace
    {
        // Storage buffers report their element size, blocks their total size. Zero means no size to check.
        struct StandardResource
        {
            const char* Name;
            uint32_t Space;
            uint32_t Binding;
            SpvReflectDescriptorType Type;
            std::size_t Size;
        };

        constexpr StandardResource kStandardResources[] = {
            { "FrameBlock",    shader_bindings::kFrameSpace, shader_bindings::kFrameBlock,    SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER, sizeof(FrameBlock) },
            { "Lights",        shader_bindings::kFrameSpace, shader_bindings::kLights,        SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER, sizeof(GpuLight) },
            { "Shadows",       shader_bindings::kFrameSpace, shader_bindings::kShadows,       SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER, sizeof(GpuShadow) },
            { "Objects",       shader_bindings::kFrameSpace, shader_bindings::kObjects,       SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER, sizeof(GpuObject) },
            { "ShadowAtlas",   shader_bindings::kFrameSpace, shader_bindings::kShadowAtlas,   SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE,  0 },
            { "Views",         shader_bindings::kFrameSpace, shader_bindings::kViews,         SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER, sizeof(GpuView) },
            { "LinearWrap",    shader_bindings::kFrameSpace, shader_bindings::kLinearWrap,    SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER,        0 },
            { "LinearClamp",   shader_bindings::kFrameSpace, shader_bindings::kLinearClamp,   SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER,        0 },
            { "PointClamp",    shader_bindings::kFrameSpace, shader_bindings::kPointClamp,    SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER,        0 },
            { "ShadowCompare", shader_bindings::kFrameSpace, shader_bindings::kShadowCompare, SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER,        0 },
        };

        std::size_t ReflectedSize(const SpvReflectDescriptorBinding& binding)
        {
            if (binding.descriptor_type != SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER)
                return binding.block.size;

            // A StructuredBuffer is a struct holding one runtime array
            const SpvReflectTypeDescription* type = binding.type_description;
            return type && type->member_count > 0 ? type->members[0].traits.array.stride : 0;
        }

        // A cbuffer has no variable name in the SPIR-V, only its type does
        const char* GetResourceName(const SpvReflectDescriptorBinding& binding)
        {
            if (binding.name && binding.name[0] != '\0')
                return binding.name;

            return binding.type_description && binding.type_description->type_name ? binding.type_description->type_name : "<unnamed>";
        }

        bool CheckStandardResource(const SpvReflectDescriptorBinding& binding)
        {
            for (const StandardResource& resource : kStandardResources)
            {
                if (resource.Space != binding.set || resource.Binding != binding.binding)
                    continue;

                if (resource.Type != binding.descriptor_type)
                {
                    LOG_ERROR("[Shader] '{}' in space{} has the wrong resource type for '{}'", GetResourceName(binding), binding.set, resource.Name);
                    return false;
                }

                const std::size_t size = ReflectedSize(binding);
                if (resource.Size != 0 && size != resource.Size)
                {
                    LOG_ERROR("[Shader] '{}' is {} bytes in the shader but {} in the engine", resource.Name, size, resource.Size);
                    return false;
                }

                return true;
            }

            LOG_ERROR("[Shader] '{}' uses binding {} of space{}, which the engine doesn't provide", GetResourceName(binding), binding.binding, binding.set);
            return false;
        }

        // What a block member is, or none for what no material value can name: an array, a struct, or a scalar that isn't
        // 32 bits. A bool is stored as a 32-bit uint.
        std::optional<ShaderDataType> MemberType(const SpvReflectBlockVariable& member)
        {
            const SpvReflectTypeDescription* type = member.type_description;

            if (!type || (type->type_flags & (SPV_REFLECT_TYPE_FLAG_ARRAY | SPV_REFLECT_TYPE_FLAG_STRUCT)) || member.array.dims_count > 0)
                return std::nullopt;

            const SpvReflectTypeFlags flags = type->type_flags;
            ShaderScalar scalar{};

            if (flags & SPV_REFLECT_TYPE_FLAG_BOOL)
                scalar = ShaderScalar::UInt;
            else if (flags & SPV_REFLECT_TYPE_FLAG_FLOAT)
                scalar = ShaderScalar::Float;
            else if (flags & SPV_REFLECT_TYPE_FLAG_INT)
                scalar = type->traits.numeric.scalar.signedness ? ShaderScalar::Int : ShaderScalar::UInt;
            else
                return std::nullopt;

            if (!(flags & SPV_REFLECT_TYPE_FLAG_BOOL) && type->traits.numeric.scalar.width != 32)
                return std::nullopt;

            if (flags & SPV_REFLECT_TYPE_FLAG_MATRIX)
            {
                // The compiler turns HLSL's rows into SPIR-V's columns
                const uint32_t rows = type->traits.numeric.matrix.column_count;
                const uint32_t columns = type->traits.numeric.matrix.row_count;

                if (rows < 2 || rows > 4 || columns < 2 || columns > 4)
                    return std::nullopt;

                return shader_data::MatrixType(scalar, rows, columns);
            }

            uint32_t components = 1;

            if (flags & SPV_REFLECT_TYPE_FLAG_VECTOR)
                components = type->traits.numeric.vector.component_count;

            if (components < 1 || components > 4)
                return std::nullopt;

            const ShaderDataType first = scalar == ShaderScalar::Float ? ShaderDataType::Float
                                       : scalar == ShaderScalar::Int ? ShaderDataType::Int : ShaderDataType::UInt;
            return static_cast<ShaderDataType>(static_cast<int>(first) + static_cast<int>(components) - 1);
        }

        bool AddMaterialResource(const SpvReflectDescriptorBinding& binding, bool vertex, ShaderInterface& result, ShaderNames& seen)
        {
            switch (binding.descriptor_type)
            {
                case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
                {
                    if (result.MaterialBlockSize > 0 && result.MaterialBlockBinding != binding.binding)
                    {
                        LOG_ERROR("[Shader] A shader can have only one constant buffer in space{}, '{}' is a second one", shader_bindings::kMaterialSpace, GetResourceName(binding));
                        return false;
                    }

                    result.MaterialBlockSize = binding.block.size;
                    result.MaterialBlockBinding = binding.binding;
                    (vertex ? result.MaterialBlockInVertex : result.MaterialBlockInPixel) = true;

                    for (uint32_t i = 0; i < binding.block.member_count; ++i)
                    {
                        const SpvReflectBlockVariable& member = binding.block.members[i];
                        const PropertyId id(member.name);

                        const bool known = seen.contains(id);

                        if (!AddShaderName(seen, id, member.name))
                            continue;

                        const std::optional<ShaderDataType> type = MemberType(member);

                        if (!type)
                        {
                            // The shader still loads. Its bytes are in the block and stay zero.
                            if (!known)
                                LOG_WARN("[Shader] The material member '{}' is an array, a struct or not 32 bits, so no material can set it and it stays zero", member.name);

                            continue;
                        }

                        result.Properties[id] = ShaderPropertyInfo{
                            .Offset = member.offset,
                            .Size = member.size,
                            .Type = *type,
                            .MatrixStride = shader_data::IsMatrix(*type) ? member.numeric.matrix.stride : 0,
                            .RowMajor = shader_data::IsMatrix(*type) && !(member.decoration_flags & SPV_REFLECT_DECORATION_ROW_MAJOR),
                            .Name = member.name };
                    }

                    return true;
                }
                case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
                {
                    const PropertyId id(binding.name);

                    if (!AddShaderName(seen, id, binding.name))
                        return true;

                    ShaderMaterialTexture& texture = result.Textures[id];
                    texture.Name = binding.name;
                    texture.Binding = binding.binding;
                    (vertex ? texture.Vertex : texture.Pixel) = true;
                    return true;
                }
                case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER:
                    LOG_ERROR("[Shader] Sampler '{}' can't be in space{}, use one of the shared samplers from crimson/bindings.hlsli", GetResourceName(binding), shader_bindings::kMaterialSpace);
                    return false;
                default:
                    LOG_ERROR("[Shader] '{}' in space{} has a resource type materials don't support", GetResourceName(binding), shader_bindings::kMaterialSpace);
                    return false;
            }
        }

        uint8_t ReflectColorOutputs(const SpvReflectShaderModule& module)
        {
            uint32_t count = 0;
            spvReflectEnumerateOutputVariables(&module, &count, nullptr);
            std::vector<SpvReflectInterfaceVariable*> outputs(count);
            spvReflectEnumerateOutputVariables(&module, &count, outputs.data());

            uint8_t result = 0;

            for (const SpvReflectInterfaceVariable* output : outputs)
            {
                // SV_Depth and its like are built in, and have no location
                if (!(output->decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN) && output->location < 8)
                    result |= static_cast<uint8_t>(1u << output->location);
            }

            return result;
        }

        enum class Stage
        {
            Vertex,
            Pixel,
            PixelDepth
        };

        bool ReflectStage(std::span<const uint32_t> spirv, Stage stage, ShaderInterface& result, ShaderNames& seen)
        {
            SpvReflectShaderModule module;
            if (spvReflectCreateShaderModule(spirv.size_bytes(), spirv.data(), &module) != SPV_REFLECT_RESULT_SUCCESS)
            {
                LOG_ERROR("[Shader] Failed to reflect a shader stage");
                return false;
            }

            uint32_t count = 0;
            spvReflectEnumerateDescriptorBindings(&module, &count, nullptr);
            std::vector<SpvReflectDescriptorBinding*> bindings(count);
            spvReflectEnumerateDescriptorBindings(&module, &count, bindings.data());

            bool valid = true;

            for (const SpvReflectDescriptorBinding* binding : bindings)
            {
                if (binding->set == shader_bindings::kMaterialSpace)
                {
                    valid = AddMaterialResource(*binding, stage == Stage::Vertex, result, seen) && valid;
                }
                else if (binding->set == shader_bindings::kFrameSpace)
                {
                    valid = CheckStandardResource(*binding) && valid;
                }
                else
                {
                    LOG_ERROR("[Shader] '{}' is in space{}, only spaces 0 to {} exist", GetResourceName(*binding), binding->set, shader_bindings::kMaterialSpace);
                    valid = false;
                }
            }

            uint32_t pushConstantCount = 0;
            spvReflectEnumeratePushConstantBlocks(&module, &pushConstantCount, nullptr);
            std::vector<SpvReflectBlockVariable*> pushConstants(pushConstantCount);
            spvReflectEnumeratePushConstantBlocks(&module, &pushConstantCount, pushConstants.data());

            for (const SpvReflectBlockVariable* block : pushConstants)
            {
                if (block->size != sizeof(DrawData))
                {
                    LOG_ERROR("[Shader] The push constant is {} bytes in the shader but {} in the engine", block->size, sizeof(DrawData));
                    valid = false;
                }
            }

            if (stage == Stage::Pixel)
                result.ColorOutputs = ReflectColorOutputs(module);

            spvReflectDestroyShaderModule(&module);
            return valid;
        }
    }

    bool AddShaderName(ShaderNames& seen, PropertyId id, std::string_view name)
    {
        const auto [found, added] = seen.try_emplace(id, name);

        if (added || found->second == name)
            return true;

        LOG_ERROR("[Shader] '{}' and '{}' have the same property id", found->second, name);
        return false;
    }

    std::optional<ShaderInterface> ReflectShaderInterface(const ShaderBinary& binary)
    {
        ShaderInterface result;
        ShaderNames seen;

        if (!ReflectStage(binary.VertexInterface, Stage::Vertex, result, seen) || !ReflectStage(binary.PixelInterface, Stage::Pixel, result, seen))
            return std::nullopt;

        // What only PSDepth uses has to be in the material's layout too
        if (!binary.PixelDepthInterface.empty() && !ReflectStage(binary.PixelDepthInterface, Stage::PixelDepth, result, seen))
            return std::nullopt;

        for (const auto& [name, annotation] : binary.Annotations)
        {
            if (const auto texture = result.Textures.find(PropertyId(name)); texture != result.Textures.end())
            {
                texture->second.Default = annotation.Texture;
                continue;
            }

            const auto property = result.Properties.find(PropertyId(name));
            if (property == result.Properties.end())
                continue;

            property->second.Range = annotation.Range;

            const uint32_t components = shader_data::ComponentCount(property->second.Type);

            if (annotation.Default.size() == components)
                property->second.Default = annotation.Default;
            else if (!annotation.Default.empty())
                LOG_WARN("[Shader] The default of '{}' has {} values, which doesn't fit its {} components", name, annotation.Default.size(), components);
        }

        return result;
    }
}
