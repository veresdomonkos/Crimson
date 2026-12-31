#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <variant>
#include <vector>
#include <unordered_map>

#include "vulkan_include.hpp"

#include "crimson/renderer/buffer_layout.hpp"
#include "crimson/renderer/buffers.hpp"
#include "crimson/renderer/frame_recorder.hpp"
#include "crimson/renderer/material_settings.hpp"
#include "crimson/renderer/resource_handles.hpp"
#include "crimson/renderer/texture.hpp"
#include "crimson/renderer/draw_material.hpp"
#include "crimson/renderer/shader_reflection.hpp"
#include "vulkan_allocator.hpp"

namespace crimson::vulkan
{
    struct VulkanTexture
    {
        vk::Image Image;
        vk::raii::ImageView View{ nullptr };
        vk::raii::ImageView AttachmentView{ nullptr }; // only for depth-stencil formats, View is depth-only there
        AllocatedImage Allocation; // empty for swapchain images, which the swapchain owns

        vk::Format Format = vk::Format::eUndefined;
        vk::ImageLayout Layout = vk::ImageLayout::eUndefined;
        vk::ImageAspectFlags Aspect = vk::ImageAspectFlagBits::eColor;

        // What it was created with: its size, and the rules of updating it
        TextureInfo Info;

        SurfaceHandle Surface; // that it is the back buffer of, if any
    };

    // What a window is presented through, for as long as it has an area
    struct VulkanSwapchain
    {
        vk::raii::SwapchainKHR Handle{ nullptr };
        glm::uvec2 Size{}; // that it was made for, as the window says it
        // That it was made for, and not the present mode it got, as a driver may only have the one for On
        crimson::VSync VSync = crimson::VSync::On;

        // The images stay here. What the back buffer's handle names only describes them, so a pass's textures are looked up
        // with VulkanRenderer::AttachmentOf, which is enough as a back buffer can only be drawn to.
        std::vector<VulkanTexture> Images;
        std::vector<vk::raii::Semaphore> ImageAvailable; // one per frame in flight
        std::vector<vk::raii::Semaphore> RenderFinished; // one per image

        std::optional<uint32_t> Acquired; // the image the frame being made draws to
        bool IsOutOfDate = false;
    };

    struct VulkanSurface
    {
        // Null for a window that is never shown, whose back buffer is an ordinary texture
        vk::raii::SurfaceKHR Handle{ nullptr };
        std::optional<VulkanSwapchain> Swapchain; // destroyed before the surface it is made of
        TextureHandle BackBuffer;
    };

    // How many copies of a Dynamic or Stream buffer there are: one for each frame in flight, which may still be reading it,
    // and one for the frame being recorded
    constexpr size_t kBufferVersions = kMaxFramesInFlight + 1;

    // Moves on to the next of count copies the first time it is asked in a frame, and says which one this frame's update
    // writes. The frames before it read at most the two copies before the current one, so the next is free.
    inline uint32_t AdvanceVersion(uint32_t& current, uint64_t& updatedFrame, uint64_t frameNumber, size_t count)
    {
        if (updatedFrame != frameNumber)
        {
            current = static_cast<uint32_t>((current + 1) % count);
            updatedFrame = frameNumber;
        }

        return current;
    }

    // The copies of one buffer. A Static buffer has one, and the others one per version.
    struct VulkanBufferCopies
    {
        std::vector<AllocatedBuffer> Versions;
        uint32_t Current = 0;
        uint64_t UpdatedFrame = std::numeric_limits<uint64_t>::max();

        // What a draw reads
        [[nodiscard]] vk::Buffer Get() const { return Versions[Current].Get(); }
        explicit operator bool() const { return !Versions.empty(); }

        // What an update writes. The first update of a frame moves on to the next copy, which no frame in flight reads:
        // the frames before this one read at most the two copies before the current one.
        [[nodiscard]] AllocatedBuffer& ForUpdate(uint64_t frameNumber)
        {
            return Versions[AdvanceVersion(Current, UpdatedFrame, frameNumber, Versions.size())];
        }
    };

    struct VulkanVertexBuffer
    {
        VulkanBufferCopies Buffer;
        vk::DeviceSize Size = 0;
        BufferLayout Layout;
        BufferUsage Usage{};
    };

    struct VulkanIndexBuffer
    {
        VulkanBufferCopies Buffer;
        vk::DeviceSize Size = 0;
        IndexType Type{};
        BufferUsage Usage{};
    };

    struct VulkanShader
    {
        vk::raii::ShaderModule Vertex{ nullptr };
        vk::raii::ShaderModule Fragment{ nullptr };
        vk::raii::ShaderModule FragmentDepth{ nullptr }; // null without PSDepth, and then a depth pass has no fragment stage

        vk::raii::DescriptorSetLayout MaterialSetLayout{ nullptr };
        vk::raii::PipelineLayout PipelineLayout{ nullptr };

        ShaderInterface Interface;
    };

    struct VulkanGraphicsPipeline
    {
        vk::PipelineLayout Layout; // owned by the shader
        vk::raii::Pipeline Pipeline{ nullptr };
    };

    struct VulkanMaterial
    {
        ShaderHandle Shader;
        MaterialSettings Settings;

        // What the material is as the shader's block, a CPU copy for the draws that have properties
        std::vector<std::byte> Block;

        // The textures it has, by slot, for the draws that have properties
        MaterialTextures Textures;

        // Like a buffer that changes, it has a copy for each frame that may still read it: an update writes the next one,
        // and a draw binds the current one. There are no buffers when the shader has no block, but there are sets.
        uint32_t Current = 0;
        uint64_t UpdatedFrame = std::numeric_limits<uint64_t>::max();
        std::vector<AllocatedBuffer> Buffers;
        std::vector<vk::raii::DescriptorSet> Sets;
    };

    // A texture update that waits for the next frame to copy it. The caller's data was copied to the staging buffer.
    struct PendingTextureUpload
    {
        TextureHandle Texture;
        TextureRegion Region;
        AllocatedBuffer Staging;
    };

    struct VulkanResourceTraits
    {
        using Texture         = VulkanTexture;
        using VertexBuffer    = VulkanVertexBuffer;
        using IndexBuffer     = VulkanIndexBuffer;
        using Shader          = VulkanShader;
        using Material        = VulkanMaterial;
        using Surface         = VulkanSurface;

        // What waits for the frames in flight before it is freed. A cached pipeline and the staging buffer of a texture
        // update have no handle.
        using RetiredObject   = std::variant<VertexBuffer, IndexBuffer, Shader, Material, Texture, VulkanGraphicsPipeline, AllocatedBuffer>;
    };
}
