#include "vulkan_renderer.hpp"
#include "crimson/core/log.hpp"
#include "crimson/core/profiler.hpp"
#include <bit>
#include <cstring>
#include <vector>

namespace crimson::vulkan
{
    // A swapchain image is shown with its first row at the top of the window, where OpenGL shows the last row of its default
    // framebuffer. Passes to it are flipped vertically, so clip space's +Y is the top of the window with both APIs, and a
    // RenderRect counts rows from clip space's -Y edge on every texture, as in OpenGL.
    static vk::Rect2D ToFramebuffer(const RenderRect& rect, const PassTarget& target)
    {
        const int32_t y = target.IsPresented ? static_cast<int32_t>(target.Size.height) - rect.Y - static_cast<int32_t>(rect.Height) : rect.Y;
        return vk::Rect2D{ vk::Offset2D{ rect.X, y }, vk::Extent2D{ rect.Width, rect.Height } };
    }

    static void SetViewport(const vk::raii::CommandBuffer& cmdBuffer, const RenderRect& rect, const PassTarget& target)
    {
        const vk::Rect2D area = ToFramebuffer(rect, target);
        const auto x = static_cast<float>(area.offset.x);
        const auto y = static_cast<float>(area.offset.y);
        const auto width = static_cast<float>(area.extent.width);
        const auto height = static_cast<float>(area.extent.height);

        // A negative height flips the viewport
        cmdBuffer.setViewport(0, target.IsPresented
            ? vk::Viewport{ x, y + height, width, -height, 0.0f, 1.0f }
            : vk::Viewport{ x, y, width, height, 0.0f, 1.0f });
    }

    static void SetScissor(const vk::raii::CommandBuffer& cmdBuffer, const RenderRect& rect, const PassTarget& target)
    {
        cmdBuffer.setScissor(0, ToFramebuffer(rect, target));
    }

    VulkanRenderer::VulkanRenderer(VulkanDevice& device, VulkanResourceManager& resourceManager)
        : m_device(device), m_resourceManager(resourceManager)
    {
        InitializeSynchronizationAndCommands();
        InitGlobals();
    }

    VulkanRenderer::~VulkanRenderer()
    {
        m_device.WaitIdle();

        TracyVkDestroy(m_tracyContext);
    }

    void VulkanRenderer::InitializeSynchronizationAndCommands()
    {
        const vk::raii::Device& device = m_device.GetDevice();

        vk::CommandPoolCreateInfo poolInfo{};
        poolInfo.flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer;
        poolInfo.queueFamilyIndex = m_device.GetGraphicsQueueFamily();

        m_commandPool = device.createCommandPool(poolInfo);

        vk::CommandBufferAllocateInfo allocInfo{};
        allocInfo.commandPool = *m_commandPool;
        allocInfo.level = vk::CommandBufferLevel::ePrimary;
        allocInfo.commandBufferCount = static_cast<uint32_t>(kMaxFramesInFlight);

        std::vector<vk::raii::CommandBuffer> buffers = device.allocateCommandBuffers(allocInfo);

        vk::FenceCreateInfo fenceInfo{};
        fenceInfo.flags = vk::FenceCreateFlagBits::eSignaled;

        for (uint32_t i = 0; i < kMaxFramesInFlight; i++)
        {
            m_inFlight[i].CommandBuffer = std::move(buffers[i]);
            m_inFlight[i].InFlightFence = device.createFence(fenceInfo);
        }

        m_tracyContext = TracyVkContext(
            static_cast<VkPhysicalDevice>(*m_device.GetPhysicalDevice()),
            static_cast<VkDevice>(*device),
            static_cast<VkQueue>(*m_device.GetGraphicsQueue()),
            static_cast<VkCommandBuffer>(*m_inFlight[0].CommandBuffer));
    }

    void VulkanRenderer::InitGlobals()
    {
        const vk::raii::Device& device = m_device.GetDevice();
        const VmaAllocator allocator = m_device.GetAllocator();

        const vk::DescriptorSetLayout frameLayout = m_resourceManager.GetFrameSetLayout();

        for (InFlightFrame& resources : m_inFlight)
        {
            resources.DescriptorSet = m_resourceManager.AllocateDescriptorSet(frameLayout);

            resources.FrameBlockBuffer = CreateAllocatedBuffer(allocator, sizeof(FrameBlock), vk::BufferUsageFlagBits::eUniformBuffer, BufferMemory::HostMapped);

            if (!resources.FrameBlockBuffer)
            {
                LOG_ERROR("[Vulkan Renderer] Failed to create the frame UBO");
                return;
            }

            vk::DescriptorBufferInfo frameBufferInfo{};
            frameBufferInfo.buffer = resources.FrameBlockBuffer.Get();
            frameBufferInfo.offset = 0;
            frameBufferInfo.range = sizeof(FrameBlock);

            vk::WriteDescriptorSet frameWrite{};
            frameWrite.dstSet = *resources.DescriptorSet;
            frameWrite.dstBinding = shader_bindings::kFrameBlock;
            frameWrite.descriptorType = vk::DescriptorType::eUniformBuffer;
            frameWrite.descriptorCount = 1;
            frameWrite.pBufferInfo = &frameBufferInfo;

            device.updateDescriptorSets(frameWrite, nullptr);

            // Every binding has to point at something before the first frame, whatever it ends up holding
            constexpr std::size_t kInitialStorageSize = 16 * 1024;
            UploadStorageBuffer(resources, resources.Lights, shader_bindings::kLights, nullptr, kInitialStorageSize);
            UploadStorageBuffer(resources, resources.Shadows, shader_bindings::kShadows, nullptr, kInitialStorageSize);
            UploadStorageBuffer(resources, resources.Objects, shader_bindings::kObjects, nullptr, kInitialStorageSize);
            UploadStorageBuffer(resources, resources.Views, shader_bindings::kViews, nullptr, kInitialStorageSize);
        }
    }

    // Only call this for a frame whose fence has been waited on, as it can free the buffer the frame used last
    bool VulkanRenderer::GrowFrameBuffer(FrameHostBuffer& buffer, vk::BufferUsageFlagBits usage, vk::DeviceSize size)
    {
        if (size <= buffer.Capacity)
            return true;

        vk::DeviceSize capacity = std::max<vk::DeviceSize>(buffer.Capacity, 1);
        while (capacity < size)
            capacity *= 2;

        AllocatedBuffer created = CreateAllocatedBuffer(m_device.GetAllocator(), capacity, usage, BufferMemory::HostMapped);

        if (!created)
        {
            LOG_ERROR("[Vulkan Renderer] Failed to grow a frame buffer to {} bytes", capacity);
            return false;
        }

        buffer.Buffer = std::move(created);
        buffer.Capacity = capacity;
        return true;
    }

    // Only call this for a frame whose fence has been waited on, as it can free the buffer the frame used last
    void VulkanRenderer::UploadStorageBuffer(const InFlightFrame& resources, FrameHostBuffer& storage, uint32_t binding, const void* data, std::size_t size)
    {
        if (size > storage.Capacity)
        {
            if (!GrowFrameBuffer(storage, vk::BufferUsageFlagBits::eStorageBuffer, size))
                return;

            vk::DescriptorBufferInfo bufferInfo{};
            bufferInfo.buffer = storage.Buffer.Get();
            bufferInfo.offset = 0;
            bufferInfo.range = VK_WHOLE_SIZE;

            vk::WriteDescriptorSet write{};
            write.dstSet = *resources.DescriptorSet;
            write.dstBinding = binding;
            write.descriptorType = vk::DescriptorType::eStorageBuffer;
            write.descriptorCount = 1;
            write.pBufferInfo = &bufferInfo;

            m_device.GetDevice().updateDescriptorSets(write, nullptr);
        }

        if (data)
            std::memcpy(storage.Buffer.Mapped(), data, size);
    }

    void VulkanRenderer::PreparePropertyResources(InFlightFrame& frame, const MaterialPropertiesBudget& budget)
    {
        // The pool is only made again when this frame needs more than it has, and then for twice that at most
        if (budget.Draws > frame.PropertyPoolSets || budget.Textures > frame.PropertyPoolTextures)
        {
            frame.PropertyPoolSets = std::max(frame.PropertyPoolSets, std::bit_ceil(budget.Draws));
            frame.PropertyPoolTextures = std::max(frame.PropertyPoolTextures, std::bit_ceil(budget.Textures));

            std::array<vk::DescriptorPoolSize, 2> poolSizes{};
            poolSizes[0].type = vk::DescriptorType::eUniformBuffer;
            poolSizes[0].descriptorCount = frame.PropertyPoolSets;
            poolSizes[1].type = vk::DescriptorType::eSampledImage;
            poolSizes[1].descriptorCount = frame.PropertyPoolTextures;

            vk::DescriptorPoolCreateInfo poolInfo{};
            poolInfo.maxSets = frame.PropertyPoolSets;
            poolInfo.poolSizeCount = 2;
            poolInfo.pPoolSizes = poolSizes.data();

            // The slot's last frame is done, so nothing uses its pool anymore
            frame.PropertyPool = m_device.GetDevice().createDescriptorPool(poolInfo);
        }
        else if (*frame.PropertyPool)
        {
            frame.PropertyPool.reset();
        }

        // Nothing has bound a set of this frame yet, so the buffer can still grow
        GrowFrameBuffer(frame.PropertyBlocks, vk::BufferUsageFlagBits::eUniformBuffer, budget.BlockBytes);
        frame.PropertyCursor = 0;
    }

    vk::DescriptorSet VulkanRenderer::WritePropertySet(InFlightFrame& frame, const FramePacket& packet, const DrawItem& draw, const VulkanMaterial& material)
    {
        const vk::raii::Device& device = m_device.GetDevice();
        const VulkanShader& shader = m_resourceManager.GetShader(material.Shader);
        const std::span<const MaterialPropertyEntry> entries = packet.GetPropertyEntries(draw.Properties);

        WarnMistypedValues(entries, material.Shader, shader.Interface, m_propertyWarnings);

        // A failed growth of the block buffer leaves it too small, so the draw is skipped like one without a set
        if (shader.Interface.MaterialBlockSize > 0 && SetsValues(entries, shader.Interface) && frame.PropertyCursor + shader.Interface.MaterialBlockSize > frame.PropertyBlocks.Capacity)
        {
            LOG_ERROR("[Vulkan Renderer] The block buffer of a draw with properties is too small");
            return {};
        }

        const vk::DescriptorSetLayout layout = *shader.MaterialSetLayout;
        vk::DescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.descriptorPool = *frame.PropertyPool;
        allocateInfo.descriptorSetCount = 1;
        allocateInfo.pSetLayouts = &layout;

        // Without the raii wrapper, as the sets are not freed one by one, the pool is reset
        VkDescriptorSet raw = VK_NULL_HANDLE;
        const VkResult allocated = device.getDispatcher()->vkAllocateDescriptorSets(
            static_cast<VkDevice>(*device), reinterpret_cast<const VkDescriptorSetAllocateInfo*>(&allocateInfo), &raw);

        // The pool was sized for every draw of the frame, so this is a bug and not a full pool
        if (allocated != VK_SUCCESS)
        {
            LOG_ERROR("[Vulkan Renderer] Failed to allocate the material set of a draw with properties");
            return {};
        }

        const vk::DescriptorSet set = raw;
        m_propertyWrites.clear();
        m_propertyImages.clear();
        m_propertyImages.reserve(shader.Interface.Textures.size());

        if (shader.Interface.MaterialBlockSize > 0)
        {
            const vk::DeviceSize size = shader.Interface.MaterialBlockSize;

            if (SetsValues(entries, shader.Interface))
            {
                auto* block = static_cast<std::byte*>(frame.PropertyBlocks.Buffer.Mapped()) + frame.PropertyCursor;

                WriteMaterialBlock({ block, static_cast<std::size_t>(size) }, { material.Block.data(), static_cast<std::size_t>(size) },
                                   shader.Interface, entries, packet.GetPropertyBytes(draw.Properties));

                m_propertyBuffer = vk::DescriptorBufferInfo{ frame.PropertyBlocks.Buffer.Get(), frame.PropertyCursor, size };

                const vk::DeviceSize alignment = std::max<vk::DeviceSize>(m_device.GetProperties().limits.minUniformBufferOffsetAlignment, 1);
                frame.PropertyCursor += (size + alignment - 1) / alignment * alignment;
            }
            else
            {
                m_propertyBuffer = vk::DescriptorBufferInfo{ material.Buffers[material.Current].Get(), 0, size };
            }

            vk::WriteDescriptorSet write{};
            write.dstSet = set;
            write.dstBinding = shader.Interface.MaterialBlockBinding;
            write.descriptorCount = 1;
            write.descriptorType = vk::DescriptorType::eUniformBuffer;
            write.pBufferInfo = &m_propertyBuffer;
            m_propertyWrites.push_back(write);
        }

        for (const auto& [id, slot] : shader.Interface.Textures)
        {
            const TextureHandle texture = m_resourceManager.SampledOrNone(DrawTexture(id, material.Textures, entries), id, material.Shader, m_propertyWarnings);

            m_propertyImages.push_back({ {}, *m_resourceManager.GetTexture(texture ? texture : m_resourceManager.GetDefaultTexture(slot.Default)).View, vk::ImageLayout::eShaderReadOnlyOptimal });

            vk::WriteDescriptorSet write{};
            write.dstSet = set;
            write.dstBinding = slot.Binding;
            write.descriptorCount = 1;
            write.descriptorType = vk::DescriptorType::eSampledImage;
            write.pImageInfo = &m_propertyImages.back();
            m_propertyWrites.push_back(write);
        }

        if (!m_propertyWrites.empty())
            device.updateDescriptorSets(m_propertyWrites, nullptr);

        return set;
    }

    void VulkanRenderer::SetShadowAtlas(TextureHandle shadowAtlas)
    {
        VulkanTexture& tex = m_resourceManager.GetTexture(shadowAtlas ? shadowAtlas : m_resourceManager.GetDefaultTexture(ShaderTextureDefault::White));

        // Called between frames, so frames still in flight must finish before their sets change
        m_device.WaitIdle();

        // Every frame binds it, including those without a shadow pass to have rendered to it first
        if (tex.Layout == vk::ImageLayout::eUndefined)
        {
            m_device.ImmediateSubmit([&](vk::CommandBuffer commandBuffer)
            {
                vk::ImageMemoryBarrier2 barrier{};
                barrier.srcStageMask = vk::PipelineStageFlagBits2::eNone;
                barrier.srcAccessMask = vk::AccessFlagBits2::eNone;
                barrier.dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader;
                barrier.dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead;
                barrier.oldLayout = vk::ImageLayout::eUndefined;
                barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.image = tex.Image;
                barrier.subresourceRange = vk::ImageSubresourceRange{ tex.Aspect, 0, VK_REMAINING_MIP_LEVELS, 0, 1 };

                vk::DependencyInfo dependency{};
                dependency.imageMemoryBarrierCount = 1;
                dependency.pImageMemoryBarriers = &barrier;
                commandBuffer.pipelineBarrier2(dependency);
            });

            tex.Layout = vk::ImageLayout::eShaderReadOnlyOptimal;
        }

        vk::DescriptorImageInfo imageInfo{};
        imageInfo.imageView = *tex.View;
        imageInfo.imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

        for (const InFlightFrame& resources : m_inFlight)
        {
            vk::WriteDescriptorSet write{};
            write.dstSet = *resources.DescriptorSet;
            write.dstBinding = shader_bindings::kShadowAtlas;
            write.descriptorType = vk::DescriptorType::eSampledImage;
            write.descriptorCount = 1;
            write.pImageInfo = &imageInfo;

            m_device.GetDevice().updateDescriptorSets(write, nullptr);
        }
    }

    bool VulkanRenderer::IsPresented(TextureHandle handle) const
    {
        if (!handle)
            return false;

        const SurfaceHandle surface = m_resourceManager.GetTexture(handle).Surface;
        return surface && *m_resourceManager.GetSurface(surface).Handle;
    }

    bool VulkanRenderer::HasImage(TextureHandle handle) const
    {
        if (!IsPresented(handle))
            return true;

        const std::optional<VulkanSwapchain>& swapchain = m_resourceManager.GetSurface(m_resourceManager.GetTexture(handle).Surface).Swapchain;
        return swapchain && swapchain->Acquired;
    }

    VulkanTexture& VulkanRenderer::AttachmentOf(TextureHandle handle)
    {
        VulkanTexture& texture = m_resourceManager.GetTexture(handle);

        if (!IsPresented(handle))
            return texture;

        VulkanSwapchain& swapchain = *m_resourceManager.GetSurface(texture.Surface).Swapchain;
        return swapchain.Images[*swapchain.Acquired];
    }

    PassTarget VulkanRenderer::DescribeTarget(const PassInfo& info)
    {
        PassTarget target{ .IsPresented = IsPresented(info.Colors[0]) };

        // All of them have the same size
        const auto describe = [&](TextureHandle handle, vk::Format& format)
        {
            if (!handle)
                return;

            const VulkanTexture& texture = AttachmentOf(handle);
            target.Size = vk::Extent2D{ texture.Info.Width, texture.Info.Height };
            format = texture.Format;
        };

        for (size_t i = 0; i < info.Colors.size(); ++i)
            describe(info.Colors[i], target.Formats.Colors[i]);

        describe(info.Depth, target.Formats.Depth);
        return target;
    }

    void VulkanRenderer::TransitionImage(const vk::raii::CommandBuffer& cmd, VulkanTexture& texture, vk::ImageLayout newLayout)
    {
        // Between two passes that draw to the same image there has to be a barrier, though its layout stays the same
        const bool isDrawnTo = newLayout == vk::ImageLayout::eColorAttachmentOptimal || newLayout == vk::ImageLayout::eDepthStencilAttachmentOptimal;
        if (texture.Layout == newLayout && !isDrawnTo) return;

        const bool isDepth = static_cast<bool>(texture.Aspect & vk::ImageAspectFlagBits::eDepth);

        vk::PipelineStageFlags2 srcStage = vk::PipelineStageFlagBits2::eNone;
        vk::AccessFlags2        srcAccess = vk::AccessFlagBits2::eNone;
        vk::PipelineStageFlags2 dstStage = vk::PipelineStageFlagBits2::eNone;
        vk::AccessFlags2        dstAccess = vk::AccessFlagBits2::eNone;

        switch (texture.Layout)
        {
        case vk::ImageLayout::eUndefined:
        case vk::ImageLayout::ePresentSrcKHR:
            // must chain with the acquire semaphore (waits at COLOR_ATTACHMENT_OUTPUT)
            srcStage = isDepth ? vk::PipelineStageFlagBits2::eNone : vk::PipelineStageFlagBits2::eColorAttachmentOutput;
            break;
        case vk::ImageLayout::eColorAttachmentOptimal:
            srcStage  = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
            srcAccess = vk::AccessFlagBits2::eColorAttachmentWrite;
            break;
        case vk::ImageLayout::eDepthStencilAttachmentOptimal:
            srcStage  = vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests;
            srcAccess = vk::AccessFlagBits2::eDepthStencilAttachmentWrite;
            break;
        case vk::ImageLayout::eShaderReadOnlyOptimal:
            srcStage = vk::PipelineStageFlagBits2::eFragmentShader; // execution dependency (WAR)
            break;
        default:
            srcStage = vk::PipelineStageFlagBits2::eAllCommands;
            srcAccess = vk::AccessFlagBits2::eMemoryWrite;
            break;
        }

        switch (newLayout)
        {
        case vk::ImageLayout::eColorAttachmentOptimal:
            dstStage  = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
            dstAccess = vk::AccessFlagBits2::eColorAttachmentWrite | vk::AccessFlagBits2::eColorAttachmentRead;
            break;
        case vk::ImageLayout::eDepthStencilAttachmentOptimal:
            dstStage  = vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests;
            dstAccess = vk::AccessFlagBits2::eDepthStencilAttachmentRead | vk::AccessFlagBits2::eDepthStencilAttachmentWrite;
            break;
        case vk::ImageLayout::eShaderReadOnlyOptimal:
            dstStage  = vk::PipelineStageFlagBits2::eFragmentShader;
            dstAccess = vk::AccessFlagBits2::eShaderSampledRead;
            break;
        case vk::ImageLayout::ePresentSrcKHR:
            break; // NONE/NONE, the submit's signal semaphore covers it
        default:
            dstStage = vk::PipelineStageFlagBits2::eAllCommands;
            dstAccess = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite;
            break;
        }

        vk::ImageMemoryBarrier2 barrier{};
        barrier.srcStageMask = srcStage;   barrier.srcAccessMask = srcAccess;
        barrier.dstStageMask = dstStage;   barrier.dstAccessMask = dstAccess;
        barrier.oldLayout = texture.Layout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = texture.Image;
        barrier.subresourceRange = vk::ImageSubresourceRange{ texture.Aspect, 0, VK_REMAINING_MIP_LEVELS, 0, 1 };

        vk::DependencyInfo dep{};
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &barrier;

        cmd.pipelineBarrier2(dep);
        texture.Layout = newLayout;
    }

    void VulkanRenderer::ExecutePass(const vk::raii::CommandBuffer& cmdBuffer, const PassRecord& pass, const FramePacket& packet)
    {
        const PassInfo& info = pass.GetInfo();

        // Debug builds log why
        if (FindAttachmentProblem(info, [this](TextureHandle texture) { return m_resourceManager.FindPassTexture(texture); }))
            return;

        // A window that couldn't be drawn to, or that the frame didn't present
        if (!HasImage(info.Colors[0]))
            return;

        CRIMSON_PROFILE_SCOPE_DYNAMIC(info.Name);
        TracyVkZoneTransient(m_tracyContext, passZone, static_cast<VkCommandBuffer>(*cmdBuffer), info.Name, true);

        // What the pass samples has to be readable before it starts. Every pass also leaves the textures it drew to readable
        // when it ends, so for now this only changes something for a texture nothing has drawn to yet.
        for (const TextureHandle read : info.Reads)
        {
            if (read)
                MakeReadable(cmdBuffer, m_resourceManager.GetTexture(read));
        }

        // What the draws' properties sample has to be readable too, and can't change inside rendering. A texture the UI shows can
        // be one that a pass of this frame rendered to.
        for (const DrawItem& draw : pass.GetDraws())
        {
            if (!draw.Properties)
                continue;

            for (const MaterialPropertyEntry& entry : packet.GetPropertyEntries(draw.Properties))
            {
                if (entry.Texture)
                    MakeReadable(cmdBuffer, m_resourceManager.GetTexture(entry.Texture));
            }
        }

        const PassTarget target = DescribeTarget(info);
        const RenderRect passArea = info.Viewport.value_or(RenderRect{ 0, 0, target.Size.width, target.Size.height });

        BeginRendering(cmdBuffer, info, target, passArea);

        // BeginRendering set the viewport to the pass's area, which the first draw's view may not have
        m_bound.DrawPushed = false;

        const std::span<const DrawItem> draws = pass.GetDraws();

        BuildDrawOrder(draws, m_resourceManager, m_drawOrder, info.Kind);
        for (const DrawSortEntry& sorted : m_drawOrder)
            ExecuteDraw(cmdBuffer, draws[sorted.Index], target, packet, passArea, info.Kind);

        EndPass(cmdBuffer, info);
    }

    void VulkanRenderer::EndPass(const vk::raii::CommandBuffer& cmdBuffer, const PassInfo& info)
    {
        cmdBuffer.endRendering();

        for (const TextureHandle attachment : info.Attachments())
        {
            if (attachment)
                MakeReadable(cmdBuffer, AttachmentOf(attachment));
        }
    }

    void VulkanRenderer::MakeReadable(const vk::raii::CommandBuffer& cmdBuffer, VulkanTexture& texture)
    {
        // An image that wasn't made to be sampled can't have the layout
        if (HasTextureUsage(texture.Info.Usage, TextureUsage::Sampled))
            TransitionImage(cmdBuffer, texture, vk::ImageLayout::eShaderReadOnlyOptimal);
    }

    void VulkanRenderer::BeginRendering(const vk::raii::CommandBuffer& cmdBuffer, const PassInfo& info, const PassTarget& target, const RenderRect& area)
    {
        const ClearInfo& clear = info.Clear;
        const bool clearColor = HasClearFlag(clear.Flags, ClearFlags::Color);
        const bool clearDepth = HasClearFlag(clear.Flags, ClearFlags::Depth);
        const bool clearStencil = HasClearFlag(clear.Flags, ClearFlags::Stencil);

        std::array<vk::RenderingAttachmentInfo, kMaxPassColors> colorAttachments{};

        for (size_t i = 0; i < info.Colors.size(); ++i)
        {
            // An empty one has no view, so nothing is written there
            if (!info.Colors[i])
                continue;

            VulkanTexture& color = AttachmentOf(info.Colors[i]);
            TransitionImage(cmdBuffer, color, vk::ImageLayout::eColorAttachmentOptimal);

            vk::RenderingAttachmentInfo& attachment = colorAttachments[i];
            attachment.imageView = *color.View;
            attachment.imageLayout = vk::ImageLayout::eColorAttachmentOptimal;
            attachment.loadOp = clearColor ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eLoad;
            attachment.storeOp = vk::AttachmentStoreOp::eStore;
            attachment.clearValue.color = vk::ClearColorValue(clear.Color.r, clear.Color.g, clear.Color.b, clear.Color.a);
        }

        vk::RenderingAttachmentInfo depthAttachment{};
        vk::RenderingAttachmentInfo stencilAttachment{};
        const bool hasDepth = static_cast<bool>(info.Depth);
        bool hasStencil = false;

        if (hasDepth)
        {
            VulkanTexture& depth = AttachmentOf(info.Depth);
            TransitionImage(cmdBuffer, depth, vk::ImageLayout::eDepthStencilAttachmentOptimal);

            hasStencil = static_cast<bool>(depth.Aspect & vk::ImageAspectFlagBits::eStencil);

            depthAttachment.imageView = hasStencil ? *depth.AttachmentView : *depth.View;
            depthAttachment.imageLayout = vk::ImageLayout::eDepthStencilAttachmentOptimal;
            depthAttachment.loadOp = clearDepth ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eLoad;
            depthAttachment.storeOp = vk::AttachmentStoreOp::eStore;
            depthAttachment.clearValue.depthStencil = vk::ClearDepthStencilValue(clear.Depth, clear.Stencil);

            stencilAttachment = depthAttachment;
            stencilAttachment.loadOp = clearStencil ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eLoad;
        }

        vk::RenderingInfo rendering{};
        // A load op clear only touches the render area, so a pass can clear just its part of the textures
        rendering.renderArea = ToFramebuffer(area, target);
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = target.Formats.ColorCount();
        rendering.pColorAttachments = colorAttachments.data();
        if (hasDepth) rendering.pDepthAttachment = &depthAttachment;
        if (hasStencil) rendering.pStencilAttachment = &stencilAttachment;

        cmdBuffer.beginRendering(rendering);

        // Front faces wind counter-clockwise in OpenGL's window space. Vulkan's framebuffer Y points the other way, so that is
        // clockwise here, unless the pass is flipped onto a swapchain image.
        cmdBuffer.setFrontFace(target.IsPresented ? vk::FrontFace::eCounterClockwise : vk::FrontFace::eClockwise);

        SetViewport(cmdBuffer, area, target);
        SetScissor(cmdBuffer, area, target);
    }

    void VulkanRenderer::ExecuteDraw(const vk::raii::CommandBuffer& cmdBuffer, const DrawItem& draw, const PassTarget& target, const FramePacket& packet, const RenderRect& passArea, PassKind kind)
    {
        CRIMSON_PROFILE_FUNCTION();

        const std::span<const FrameView> views = packet.GetViews();

        // A view whose part of the target is outside the pass's draws nothing
        const RenderRect viewArea = ViewArea(views[draw.View.Index()], passArea);
        if (IsEmpty(viewArea)) return;

        // A draw can limit itself further, to a part of what its view shows
        const RenderRect scissor = draw.Scissor ? Intersect(viewArea, *draw.Scissor) : viewArea;
        if (IsEmpty(scissor)) return;

        VulkanVertexBuffer& vertexBuffer = m_resourceManager.GetVertexBuffer(draw.VertexBuffer);
        VulkanIndexBuffer& indexBuffer = m_resourceManager.GetIndexBuffer(draw.IndexBuffer);
        VulkanMaterial& material = m_resourceManager.GetMaterial(draw.Material);

        if (material.Sets.empty()) return;

        if (!m_bound.PipelineEntry || m_bound.Shader != material.Shader || m_bound.Settings != material.Settings || m_bound.Variant != draw.Variant
            || m_bound.Formats != target.Formats || m_bound.VertexBufferHandle != draw.VertexBuffer || m_bound.Kind != kind)
        {
            m_bound.PipelineEntry = &m_resourceManager.GetOrCreateGraphicsPipeline({
                .Layout = vertexBuffer.Layout, .Shader = material.Shader, .Formats = target.Formats, .Settings = material.Settings, .Variant = draw.Variant, .Kind = kind
            });
            m_bound.Shader = material.Shader;
            m_bound.Settings = material.Settings;
            m_bound.Variant = draw.Variant;
            m_bound.Formats = target.Formats;
            m_bound.VertexBufferHandle = draw.VertexBuffer;
            m_bound.Kind = kind;
        }

        const VulkanGraphicsPipeline& pipeline = *m_bound.PipelineEntry;
        if (!*pipeline.Pipeline) return;

        if (m_bound.Pipeline != *pipeline.Pipeline)
        {
            cmdBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, *pipeline.Pipeline);
            m_bound.Pipeline = *pipeline.Pipeline;
            ++m_stats.PipelineBinds;
        }

        // Each shader has its own layout. The frame set and the push constant are the same
        // in all of them and stay valid, but the material set differs, so a new layout invalidates it.
        if (m_bound.Layout != pipeline.Layout)
        {
            m_bound.Layout = pipeline.Layout;
            m_bound.MaterialSet = nullptr;
        }

        const vk::Buffer vertexBufferHandle = vertexBuffer.Buffer.Get();
        const vk::Buffer indexBufferHandle = indexBuffer.Buffer.Get();

        if (m_bound.VertexBuffer != vertexBufferHandle || m_bound.IndexBuffer != indexBufferHandle)
            ++m_stats.BufferBinds;

        if (m_bound.VertexBuffer != vertexBufferHandle)
        {
            cmdBuffer.bindVertexBuffers(0, vertexBufferHandle, vk::DeviceSize{ 0 });
            m_bound.VertexBuffer = vertexBufferHandle;
        }

        if (m_bound.IndexBuffer != indexBufferHandle)
        {
            cmdBuffer.bindIndexBuffer(indexBufferHandle, 0, indexBuffer.Type == IndexType::UInt32 ? vk::IndexType::eUint32 : vk::IndexType::eUint16);
            m_bound.IndexBuffer = indexBufferHandle;
        }

        if (!m_bound.FrameSetBound)
        {
            cmdBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipeline.Layout, shader_bindings::kFrameSpace, *m_inFlight[m_inFlightIndex].DescriptorSet, nullptr);
            m_bound.FrameSetBound = true;
        }

        // A draw with properties has a set of its own, so the next draw binds its own again
        vk::DescriptorSet materialSet = *material.Sets[material.Current];

        if (draw.Properties)
        {
            materialSet = WritePropertySet(m_inFlight[m_inFlightIndex], packet, draw, material);

            if (!materialSet)
                return;
        }

        if (m_bound.MaterialSet != materialSet)
        {
            cmdBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipeline.Layout, shader_bindings::kMaterialSpace, materialSet, nullptr);
            m_bound.MaterialSet = materialSet;
            ++m_stats.MaterialBinds;
        }

        const DrawData drawData{ draw.Object.Index(), draw.View.Index() };

        // A view draws to its own part of the target, like a shadow view to its tile of the atlas
        if (!m_bound.DrawPushed || m_bound.Draw.ViewIndex != drawData.ViewIndex)
            SetViewport(cmdBuffer, viewArea, target);

        if (!m_bound.DrawPushed || m_bound.Scissor != scissor)
        {
            SetScissor(cmdBuffer, scissor, target);
            m_bound.Scissor = scissor;
        }

        if (!m_bound.DrawPushed || m_bound.Draw != drawData)
        {
            cmdBuffer.pushConstants<DrawData>(pipeline.Layout, kDrawDataStages, 0, drawData);
            m_bound.Draw = drawData;
            m_bound.DrawPushed = true;
        }

        const uint32_t total = static_cast<uint32_t>(indexBuffer.Size / Index::Size(indexBuffer.Type));
        const uint32_t indexCount = draw.CountIndices(total);
        cmdBuffer.drawIndexed(indexCount, 1, draw.FirstIndex, draw.BaseVertex, 0);

        ++m_stats.DrawCalls;
        m_stats.Triangles += indexCount / 3;
    }

    void VulkanRenderer::Submit(FrameRecorder frame)
    {
        CRIMSON_PROFILE_FUNCTION();

        m_stats = {};

        if (!frame.IsValid())
            return;

        const FramePacket& packet = frame.GetPacket();

        BeginFrame(packet);

#ifndef NDEBUG
        m_validator.Check(packet, [this](TextureHandle texture) { return m_resourceManager.FindPassTexture(texture); });
#endif

        const vk::raii::CommandBuffer& cmdBuffer = m_inFlight[m_inFlightIndex].CommandBuffer;
        const std::span<const PassRecord> passes = packet.GetPasses();
        m_stats.Passes = static_cast<uint32_t>(passes.size());

        for (const PassRecord& pass : passes)
            ExecutePass(cmdBuffer, pass, packet);

        ClearUndrawnSurfaces(cmdBuffer, packet);

        CRIMSON_PROFILE_PLOT("Draw Calls", m_stats.DrawCalls);

        EndFrame();

        m_resourceManager.FinishFrame();
    }

    void VulkanRenderer::BeginFrame(const FramePacket& packet)
    {
        const vk::raii::Device& device = m_device.GetDevice();
        InFlightFrame& frame = m_inFlight[m_inFlightIndex];

        {
            CRIMSON_PROFILE_SCOPE("Wait For Frame Fence");
            ScopedWaitTimer waitTimer(m_stats);
            (void)device.waitForFences(*frame.InFlightFence, VK_TRUE, UINT64_MAX);
        }

        // The slot's last frame is done, and so are the ones before it
        if (frame.Submitted)
            m_resourceManager.ReleaseFinished(*frame.Submitted);

        // The slot's last frame is done, so nothing reads its buffers anymore, and nothing has bound its set yet,
        // so they can still grow
        m_gpuData.Build(packet.GetLighting(), packet.GetViews(), m_clock.Tick(std::chrono::steady_clock::now()));

        std::memcpy(frame.FrameBlockBuffer.Mapped(), &m_gpuData.Block, sizeof(FrameBlock));
        UploadStorageBuffer(frame, frame.Lights, shader_bindings::kLights, m_gpuData.Lights.data(), std::span(m_gpuData.Lights).size_bytes());
        UploadStorageBuffer(frame, frame.Shadows, shader_bindings::kShadows, m_gpuData.Shadows.data(), std::span(m_gpuData.Shadows).size_bytes());

        const std::span<const GpuObject> objects = packet.GetObjects();
        UploadStorageBuffer(frame, frame.Objects, shader_bindings::kObjects, objects.data(), objects.size_bytes());
        UploadStorageBuffer(frame, frame.Views, shader_bindings::kViews, m_gpuData.Views.data(), std::span(m_gpuData.Views).size_bytes());

        PreparePropertyResources(frame, CountMaterialProperties(packet, m_resourceManager, m_device.GetProperties().limits.minUniformBufferOffsetAlignment));

        PrepareSurfaces(packet);

        frame.CommandBuffer.reset();

        vk::CommandBufferBeginInfo begin{};
        begin.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit;
        frame.CommandBuffer.begin(begin);

        // The texture updates made since the last frame
        m_resourceManager.RecordPendingUploads(*frame.CommandBuffer);
        m_bound = {};

        TracyVkCollect(m_tracyContext, static_cast<VkCommandBuffer>(*frame.CommandBuffer));
    }

    void VulkanRenderer::PrepareSurfaces(const FramePacket& packet)
    {
        m_acquired.clear();

        for (const PresentRecord& present : packet.GetPresents())
        {
            VulkanSurface* surface = m_resourceManager.FindSurface(present.Handle);

            // Its window was closed after the recording, or has no area
            if (!surface || present.Size.x == 0 || present.Size.y == 0)
                continue;

            if (!*surface->Handle)
                m_resourceManager.ResizeBackBuffer(*surface, present.Size);
            else if (AcquireImage(*surface, present.Size, present.VSync))
                m_acquired.push_back(surface);
        }
    }

    bool VulkanRenderer::AcquireImage(VulkanSurface& surface, glm::uvec2 size, VSync vsync)
    {
        CRIMSON_PROFILE_SCOPE("Acquire Swapchain Image");

        try
        {
            // A swapchain that turns out to be out of date is made again, once
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                if (!surface.Swapchain || surface.Swapchain->Size != size || surface.Swapchain->VSync != vsync || surface.Swapchain->IsOutOfDate)
                    m_resourceManager.RecreateSwapchain(surface, size, vsync);

                // None while the window has no area
                if (!surface.Swapchain)
                    return false;

                VulkanSwapchain& swapchain = *surface.Swapchain;

                ScopedWaitTimer waitTimer(m_stats);
                const auto acquired = swapchain.Handle.acquireNextImage(UINT64_MAX, *swapchain.ImageAvailable[m_inFlightIndex]);

                if (acquired.result != vk::Result::eErrorOutOfDateKHR)
                {
                    swapchain.Acquired = acquired.value;
                    return true;
                }

                swapchain.IsOutOfDate = true;
            }
        }
        catch (const std::exception& error)
        {
            LOG_ERROR("[Vulkan Renderer] Can't draw to a window: {}", error.what());
        }

        return false;
    }

    void VulkanRenderer::ClearUndrawnSurfaces(const vk::raii::CommandBuffer& cmdBuffer, const FramePacket& packet)
    {
        const auto textureOf = [this](TextureHandle texture) { return m_resourceManager.FindPassTexture(texture); };

        for (const PresentRecord& present : packet.GetPresents())
        {
            const VulkanSurface* surface = m_resourceManager.FindSurface(present.Handle);

            if (!surface || !HasImage(surface->BackBuffer) || IsDrawnTo(packet.GetPasses(), surface->BackBuffer, textureOf))
                continue;

            const PassInfo clear{ .Name = "Clear", .Colors = { surface->BackBuffer }, .Clear = { .Flags = ClearFlags::Color } };
            const PassTarget target = DescribeTarget(clear);

            BeginRendering(cmdBuffer, clear, target, { 0, 0, target.Size.width, target.Size.height });
            EndPass(cmdBuffer, clear);
        }
    }

    void VulkanRenderer::EndFrame()
    {
        InFlightFrame& frame = m_inFlight[m_inFlightIndex];
        const vk::raii::CommandBuffer& cmdBuffer = frame.CommandBuffer;

        m_waitSemaphores.clear();
        m_waitStages.clear();
        m_signalSemaphores.clear();
        m_swapchains.clear();
        m_imageIndices.clear();

        for (VulkanSurface* surface : m_acquired)
        {
            VulkanSwapchain& swapchain = *surface->Swapchain;
            const uint32_t imageIndex = *swapchain.Acquired;

            // Only now, as any number of passes can have drawn to it
            TransitionImage(cmdBuffer, swapchain.Images[imageIndex], vk::ImageLayout::ePresentSrcKHR);

            m_waitSemaphores.push_back(*swapchain.ImageAvailable[m_inFlightIndex]);
            m_waitStages.emplace_back(vk::PipelineStageFlagBits::eColorAttachmentOutput);
            m_signalSemaphores.push_back(*swapchain.RenderFinished[imageIndex]);
            m_swapchains.push_back(*swapchain.Handle);
            m_imageIndices.push_back(imageIndex);
        }

        cmdBuffer.end();

        const vk::CommandBuffer rawCmdBuffer = *cmdBuffer;

        vk::SubmitInfo submit{};
        submit.waitSemaphoreCount = static_cast<uint32_t>(m_waitSemaphores.size());
        submit.pWaitSemaphores = m_waitSemaphores.data();
        submit.pWaitDstStageMask = m_waitStages.data();
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &rawCmdBuffer;
        submit.signalSemaphoreCount = static_cast<uint32_t>(m_signalSemaphores.size());
        submit.pSignalSemaphores = m_signalSemaphores.data();

        const vk::raii::Queue& queue = m_device.GetGraphicsQueue();

        {
            CRIMSON_PROFILE_SCOPE("Queue Submit");

            // Only right before the submit that signals it again, so nothing waits forever for a frame that never ran
            m_device.GetDevice().resetFences(*frame.InFlightFence);
            queue.submit(submit, *frame.InFlightFence);
        }

        frame.Submitted = m_resourceManager.GetFrameNumber();

        if (!m_acquired.empty())
        {
            m_presentResults.assign(m_acquired.size(), vk::Result::eSuccess);

            vk::PresentInfoKHR present{};
            present.waitSemaphoreCount = static_cast<uint32_t>(m_signalSemaphores.size());
            present.pWaitSemaphores = m_signalSemaphores.data();
            present.swapchainCount = static_cast<uint32_t>(m_swapchains.size());
            present.pSwapchains = m_swapchains.data();
            present.pImageIndices = m_imageIndices.data();
            present.pResults = m_presentResults.data();

            CRIMSON_PROFILE_SCOPE("Queue Present");
            ScopedWaitTimer waitTimer(m_stats);

            try
            {
                (void)queue.presentKHR(present); // each swapchain has its own result
            }
            catch (const vk::SurfaceLostKHRError& error)
            {
                // Only that window's: the others were presented, and any worse error still leaves here
                LOG_ERROR("[Vulkan Renderer] Can't draw to a window: {}", error.what());
            }
        }

        for (size_t i = 0; i < m_acquired.size(); ++i)
        {
            VulkanSwapchain& swapchain = *m_acquired[i]->Swapchain;
            swapchain.Acquired.reset();

            if (m_presentResults[i] == vk::Result::eErrorOutOfDateKHR || m_presentResults[i] == vk::Result::eSuboptimalKHR)
                swapchain.IsOutOfDate = true;
        }

        m_lastStats = m_stats;
        m_inFlightIndex = (m_inFlightIndex + 1) % kMaxFramesInFlight;
    }
}
