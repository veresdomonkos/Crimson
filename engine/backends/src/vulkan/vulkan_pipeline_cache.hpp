#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <iterator>
#include <unordered_map>

#include "crimson/renderer/buffer_layout.hpp"
#include "crimson/renderer/frame_recorder.hpp"
#include "crimson/renderer/material_settings.hpp"
#include "crimson/renderer/resource_handles.hpp"
#include "crimson/renderer/shader_variant.hpp"
#include "hash_combine.hpp"
#include "vulkan_include.hpp"

namespace crimson::vulkan
{
    // The formats a pass draws to, eUndefined where it has no texture
    struct AttachmentFormats
    {
        std::array<vk::Format, kMaxPassColors> Colors{};
        vk::Format Depth = vk::Format::eUndefined;

        // Up to the last color that is set, as an empty one before it keeps its place
        [[nodiscard]] uint32_t ColorCount() const
        {
            const auto last = std::ranges::find_if(Colors.rbegin(), Colors.rend(), [](vk::Format format) { return format != vk::Format::eUndefined; });
            return static_cast<uint32_t>(std::distance(last, Colors.rend()));
        }

        bool operator==(const AttachmentFormats&) const = default;
    };

    // Names formats and not textures, so a texture that is made again, as when a view is resized, needs no new pipeline
    struct GraphicsPipelineInfo
    {
        BufferLayout Layout;
        ShaderHandle Shader;
        AttachmentFormats Formats;
        MaterialSettings Settings;
        ShaderVariant Variant = ShaderVariant::Main;
        PassKind Kind = PassKind::Scene;

        bool operator==(const GraphicsPipelineInfo&) const = default;
    };

    struct GraphicsPipelineInfoHash
    {
        size_t operator()(const GraphicsPipelineInfo& key) const
        {
            size_t hash = 0;

            for (const auto& element : key.Layout)
            {
                HashCombine(
                    hash,
                    std::hash<size_t>{}(
                        static_cast<size_t>(element.Type)
                    )
                );
            }

            HashCombine(hash, key.Shader.GetRaw());

            for (const vk::Format format : key.Formats.Colors)
                HashCombine(hash, static_cast<size_t>(format));

            HashCombine(hash, static_cast<size_t>(key.Formats.Depth));
            HashCombine(hash, static_cast<size_t>(key.Settings.RenderMode));
            HashCombine(hash, static_cast<size_t>(key.Settings.Cull));
            HashCombine(hash, static_cast<size_t>(key.Variant));
            HashCombine(hash, static_cast<size_t>(key.Kind));

            return hash;
        }
    };

    template <typename T>
    using GraphicsPipelineCache = std::unordered_map<GraphicsPipelineInfo, T, GraphicsPipelineInfoHash>;
}
