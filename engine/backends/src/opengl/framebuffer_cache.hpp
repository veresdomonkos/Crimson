#pragma once
#include <array>
#include <cstddef>
#include <unordered_map>
#include <glad/glad.h>

#include "crimson/renderer/frame_recorder.hpp"
#include "crimson/renderer/resource_handles.hpp"
#include "hash_combine.hpp"

namespace crimson::opengl
{
    // The textures of a framebuffer. An empty color keeps its place, so that Colors[i] is always the shader's output i.
    struct FramebufferKey
    {
        std::array<TextureHandle, kMaxPassColors> Colors{};
        TextureHandle Depth;

        bool operator==(const FramebufferKey&) const = default;
    };

    struct FramebufferKeyHash
    {
        size_t operator()(const FramebufferKey& key) const
        {
            size_t hash = 0;

            for (const TextureHandle color : key.Colors)
                HashCombine(hash, color.GetRaw());

            HashCombine(hash, key.Depth.GetRaw());

            return hash;
        }
    };

    using FramebufferCache = std::unordered_map<FramebufferKey, GLuint, FramebufferKeyHash>;
}
