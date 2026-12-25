#pragma once
#include "opengl_resource_manager.hpp"
#include "opengl_device.hpp"
#include "opengl_state_cache.hpp"
#include "crimson/renderer/draw_material.hpp"
#include "crimson/renderer/draw_sort.hpp"
#include "crimson/renderer/frame_validation.hpp"
#include "crimson/renderer/renderer.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace crimson::opengl
{
    class OpenGLRenderer : public Renderer
    {
    public:
        OpenGLRenderer(OpenGLDevice& device, OpenGLResourceManager& resourceManager);
        ~OpenGLRenderer() override;

        void Submit(FrameRecorder frame) override;
        void SetShadowAtlas(TextureHandle shadowAtlas) override;
    private:
        void ExecutePass(const PassRecord& pass, const FramePacket& packet);
        // Gives the part of its textures the pass draws to, or nothing when the driver can't draw to them
        std::optional<RenderRect> BindTarget(const PassInfo& info);
        void ClearTarget(const ClearInfo& clear);

        // The surface of a shown window that the texture is the back buffer of, or null
        [[nodiscard]] const OpenGLSurface* FindPresentedSurface(TextureHandle texture) const;
        // A presented surface that no pass drew to shows black, not what its memory held
        void ClearUndrawnSurfaces(const FramePacket& packet);
        void PresentSurfaces(const FramePacket& packet);
        // passArea is where a draw lands when its view has no viewport of its own
        void ExecuteDraw(const DrawItem& info, const FramePacket& packet, const RenderRect& passArea, PassKind kind);
        void ResetBoundState();
        void BindFrameResources();
    private:
        GLuint m_frameUBO = 0;
        GLuint m_viewsBuffer = 0;
        GLuint m_lightsBuffer = 0;
        GLuint m_shadowsBuffer = 0;
        GLuint m_objectsBuffer = 0;

        // The uniform blocks of the draws with properties that write values, one after the other, as many as the frame needs
        GLuint m_propertyBlocks = 0;
        GLintptr m_propertyCursor = 0;
        GLint m_uniformOffsetAlignment = 1;
        std::vector<std::byte> m_blockScratch;

        // Only Submit uses it. It never forgets a destroyed shader, which is fine: handles aren't reused and only a bug adds one.
        ShaderPropertyWarnings m_propertyWarnings;
        GLuint m_shadowAtlas = 0;

        OpenGLDevice& m_device;
        OpenGLResourceManager& m_resourceManager;

        std::vector<DrawSortEntry> m_drawOrder;
        FrameValidator m_validator;
        OpenGLStateCache m_state;
        MaterialHandle m_boundMaterial;
        ShaderVariant m_boundVariant = ShaderVariant::Main;
        VertexBufferHandle m_boundVertexBuffer;
        IndexBufferHandle m_boundIndexBuffer;
        ObjectId m_boundObject;

        // A view also sets the viewport, so it starts over with every pass
        ViewId m_boundView;

        // With m_boundMaterial, the pair the bound block and textures are for. None is the material as it is.
        MaterialPropertiesId m_boundProperties;
    };
}
