#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "vulkan_device.hpp"
#include "crimson/renderer/draw_material.hpp"
#include "crimson/renderer/resource_manager_base.hpp"
#include "vulkan_pipeline_cache.hpp"
#include "vulkan_resources.hpp"

namespace crimson::vulkan
{
    // The stages that read the push constant: the vertex shader for the object and the view, the pixel shader for the view
    constexpr vk::ShaderStageFlags kDrawDataStages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;

    class VulkanResourceManager : public ResourceManagerBase<VulkanResourceTraits>
    {
    public:
        explicit VulkanResourceManager(VulkanDevice& device);
        ~VulkanResourceManager() override;

        VulkanResourceManager(const VulkanResourceManager&) = delete;
        VulkanResourceManager& operator=(const VulkanResourceManager&) = delete;
        VulkanResourceManager(VulkanResourceManager&&) = delete;
        VulkanResourceManager& operator=(VulkanResourceManager&&) = delete;

        // For a window, with its surface, or none for one that is never shown. It throws when it can't be drawn to.
        crimson::Surface CreateSurface(vk::raii::SurfaceKHR windowSurface, glm::uvec2 size);
        // Waits for the GPU, as this has to happen before the window closes
        void DestroySurface(SurfaceHandle handle);

        // A swapchain for the window's size and VSync in place of the one it has, none while the window has no area. It
        // throws when it can't.
        void RecreateSwapchain(VulkanSurface& surface, glm::uvec2 size, VSync vsync);
        // The back buffer of a window that is never shown is a texture of its size
        void ResizeBackBuffer(const VulkanSurface& surface, glm::uvec2 size);

        VertexBufferHandle CreateVertexBuffer(const VertexBufferInfo& info, const void* data) override;
        void UpdateVertexBuffer(VertexBufferHandle handle, std::span<const std::byte> data) override;
        void DestroyVertexBuffer(VertexBufferHandle handle) override;

        IndexBufferHandle CreateIndexBuffer(const IndexBufferInfo& info, const void* data) override;
        void UpdateIndexBuffer(IndexBufferHandle handle, std::span<const std::byte> data) override;
        void DestroyIndexBuffer(IndexBufferHandle handle) override;

        ShaderHandle CreateShader(const ShaderBinary& binary) override;
        void DestroyShader(ShaderHandle handle) override;
        [[nodiscard]] const ShaderInterface& GetShaderInterface(ShaderHandle handle) const override { return m_shaders.Get(handle).Interface; }

        MaterialHandle CreateMaterial(ShaderHandle shaderHandle, const MaterialSettings& settings, const MaterialProperties& values) override;
        void UpdateMaterial(MaterialHandle handle, const MaterialSettings& settings, const MaterialProperties& values) override;
        void DestroyMaterial(MaterialHandle handle) override;

        TextureHandle CreateTexture(const TextureInfo& info, const void* data) override;
        void UpdateTexture(TextureHandle texture, const TextureRegion& region, const void* data) override;
        void DestroyTexture(TextureHandle handle) override;
        std::vector<std::byte> ReadColorPixels(TextureHandle texture) override;

        // From the newest pool, or from a new one when that is full, so there is no limit on how many materials there are
        [[nodiscard]] vk::raii::DescriptorSet AllocateDescriptorSet(vk::DescriptorSetLayout layout);

        [[nodiscard]] size_t GetDescriptorPoolCount() const { return m_descriptorPools.size(); }
        [[nodiscard]] vk::DescriptorSetLayout GetFrameSetLayout() const { return *m_frameSetLayout; }

        // What a slot shows when no texture was set, as its shader declares it
        [[nodiscard]] TextureHandle GetDefaultTexture(ShaderTextureDefault texture) const { return m_defaultTextures[static_cast<size_t>(texture)]; }

        VulkanGraphicsPipeline& GetOrCreateGraphicsPipeline(const GraphicsPipelineInfo& info);

        // Frees what was retired for the frames up to and including the one submitted as `submitted`, once its fence has
        // signaled. Fences on one queue signal in order, so every earlier frame is done too.
        void ReleaseFinished(uint64_t submitted);

        // Copies the texture updates made since the last frame into this one's command buffer. Updates are not copied when they
        // are made, so a texture can change while frames that sample it are in flight, and each frame samples it as it was
        // when that frame was submitted.
        void RecordPendingUploads(vk::CommandBuffer commandBuffer);
    private:
        void AddDescriptorPool();
        void CreateSamplers();
        void CreateStandardSetLayouts();
        void CreateDefaultTextures();

        void DestroyResources();

        VulkanGraphicsPipeline CreateGraphicsPipeline(const GraphicsPipelineInfo& info);

        // Empty when it can't be made
        [[nodiscard]] std::optional<VulkanTexture> MakeTexture(const TextureInfo& info, bool hasData) const;
        [[nodiscard]] VulkanTexture MakeBackBuffer(glm::uvec2 size) const;
        [[nodiscard]] std::optional<VulkanSwapchain> CreateSwapchain(vk::SurfaceKHR windowSurface, glm::uvec2 size, VSync vsync) const;

        [[nodiscard]] VulkanTexture WrapSwapchainImage(vk::Image image, vk::Format format, uint32_t width, uint32_t height) const;

        [[nodiscard]] vk::raii::ShaderModule CreateShaderModule(std::span<const uint32_t> code) const;
        void WriteMaterialTexture(vk::DescriptorSet set, uint32_t binding, const VulkanTexture& texture) const;

        // Writes the material's block and textures into one of its copies. That copy must not be bound by a frame in flight.
        void WriteVersion(VulkanMaterial& material, uint32_t version, const VulkanShader& shader) const;

        VulkanBufferCopies CreateBufferWithData(vk::DeviceSize size, vk::BufferUsageFlags usage, BufferUsage bufferUsage, const void* data) const;
        void WriteBuffer(VulkanBufferCopies& buffer, vk::DeviceSize size, BufferUsage usage, std::span<const std::byte> data);
        void CopyBuffer(vk::Buffer src, vk::Buffer dst, vk::DeviceSize size) const;

        // A host-mapped buffer holding the region's data. Empty when it couldn't be made.
        [[nodiscard]] AllocatedBuffer CreateTextureStaging(const VulkanTexture& texture, const TextureRegion& region, const void* data) const;
        void RecordTextureCopy(vk::CommandBuffer commandBuffer, VulkanTexture& texture, const TextureRegion& region, vk::Buffer staging) const;
        void FlushPendingUploads();

    private:
        VulkanDevice& m_device;
        vk::raii::Sampler m_linearWrapSampler{ nullptr };
        vk::raii::Sampler m_linearClampSampler{ nullptr };
        vk::raii::Sampler m_pointClampSampler{ nullptr };
        vk::raii::Sampler m_shadowCompareSampler{ nullptr };
        vk::raii::DescriptorSetLayout m_frameSetLayout{ nullptr };
        std::vector<vk::raii::DescriptorPool> m_descriptorPools; // a set goes back to its own pool when it is destroyed
        std::array<TextureHandle, kShaderTextureDefaultCount> m_defaultTextures; // what a material's textures show until they are set
        GraphicsPipelineCache<VulkanGraphicsPipeline> m_graphicsPipelines;
        std::vector<PendingTextureUpload> m_pendingUploads;
        ShaderPropertyWarnings m_propertyWarnings; // of CreateMaterial and UpdateMaterial, apart from the renderer's
    };
}
