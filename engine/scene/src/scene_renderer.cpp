#include "crimson/scene/scene_renderer.hpp"

#include <algorithm>
#include <array>
#include <cassert>

#include "crimson/assets/asset_database.hpp"
#include "crimson/core/log.hpp"
#include "crimson/assets/gpu/gpu_assets.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    SceneRenderer::SceneRenderer(GpuResourceManager& resources, Renderer& renderer, GpuAssets& assets, const AssetDatabase& database, ShadowAtlasSettings atlas)
        : m_resources(resources), m_renderer(renderer), m_assets(assets), m_atlas(atlas)
    {
        const RenderTargetInfo info{ .Width = atlas.AtlasSize, .Height = atlas.AtlasSize, .DepthFormat = TextureFormat::Depth32F };
        m_shadowTarget = resources.CreateRenderTarget(info);
        m_shadowAtlas = resources.GetDepthAttachment(m_shadowTarget).value();

        renderer.SetShadowAtlas(m_shadowAtlas);

        // The engine's own, so it is the same for as long as there are assets
        m_defaultMaterial = engine_materials::Default(database);
    }

    SceneRenderer::~SceneRenderer()
    {
        // The frames bind the atlas, so they must not keep it once it is destroyed
        m_renderer.SetShadowAtlas({});

        m_resources.DestroyRenderTarget(m_shadowTarget);

        if (m_screenTriangleVertices)
        {
            m_resources.DestroyVertexBuffer(m_screenTriangleVertices);
            m_resources.DestroyIndexBuffer(m_screenTriangleIndices);
        }
    }

    void SceneRenderer::CreateScreenTriangle()
    {
        if (m_screenTriangleVertices)
            return;

        // A triangle that covers the whole screen, the parts outside of it get clipped
        constexpr std::array<glm::vec3, 3> vertices = { glm::vec3(-1.0f, -1.0f, 0.0f), glm::vec3(3.0f, -1.0f, 0.0f), glm::vec3(-1.0f, 3.0f, 0.0f) };
        constexpr std::array<uint32_t, 3> indices = { 0, 1, 2 };

        m_screenTriangleVertices = m_resources.CreateVertexBuffer({ .Layout = { ShaderDataType::Float3 }, .Size = sizeof(vertices), .Usage = BufferUsage::Static }, vertices.data());
        m_screenTriangleIndices = m_resources.CreateIndexBuffer({ .Size = sizeof(indices), .Usage = BufferUsage::Static, .Type = IndexType::UInt32 }, indices.data());
    }

    MaterialHandle SceneRenderer::FindMaterial(MaterialID id) const
    {
        // What GpuAssets gives for a material that isn't there is the missing one, which is no material for these
        const MaterialHandle handle = m_assets.Get(id);
        return m_assets.IsMissing(handle) ? MaterialHandle::Invalid() : handle;
    }

    void SceneRenderer::SetToneMapMaterial(MaterialID material)
    {
        m_toneMapMaterial = material;
        CreateScreenTriangle();
    }

    void SceneRenderer::SetToneMapping(float exposure, ToneMapper mapper)
    {
        const std::pair<float, ToneMapper> values(exposure, mapper);

        if (m_toneMapping == values)
            return;

        m_toneMapping = values;
    }

    void SceneRenderer::SetOutlineMaterial(MaterialID outline)
    {
        m_outlineMaterial = outline;
        CreateScreenTriangle();
    }

    void SceneRenderer::BuildLighting(const Scene& scene, FrameLighting& lighting)
    {
        lighting.Lights.clear();

        for (const auto [handle, component, world] : scene.View<LightComponent, WorldTransformComponent>(entt::exclude<InactiveInHierarchyComponent>).each())
        {
            lighting.Lights.push_back(Light{
                .Type = component.Type,
                .Position = glm::vec3(world.Matrix[3]),
                .Direction = glm::normalize(glm::mat3(world.Matrix) * glm::vec3(0.0f, 0.0f, -1.0f)),
                .Color = component.Color.Rgb,
                .Intensity = component.Intensity,
                .Range = component.Range,
                .InnerConeAngle = glm::radians(component.InnerConeDegrees),
                .OuterConeAngle = glm::radians(component.OuterConeDegrees),
                .CastsShadow = component.CastsShadow
            });
        }

        const uint32_t skipped = BuildShadowViews(lighting.Lights, m_atlas, lighting.Shadows);

        // This runs every frame, so only say it when it starts happening
        if (skipped > 0 && !m_atlasFullLogged)
            LOG_WARN("[Shadows] No room for more shadows, {} lights will not cast them", skipped);

        m_atlasFullLogged = skipped > 0;
    }

    void SceneRenderer::Record(FrameRecorder& frame, const Scene& scene, std::span<const SceneViewInfo> views)
    {
        if (views.empty())
            return;

        m_drawables.clear();
        m_materials.clear();

        for (const auto [handle, renderer, world] : scene.View<MeshRendererComponent, WorldTransformComponent>(entt::exclude<InactiveInHierarchyComponent>).each())
        {
            // Looked up every frame, so a mesh or material that was made again is the one drawn
            const GpuMesh& mesh = m_assets.Get(renderer.MeshAsset);
            if (mesh.SubMeshes.empty())
                continue;

            const auto first = static_cast<uint32_t>(m_materials.size());

            for (size_t slot = 0; slot < mesh.MaterialSlots.size(); ++slot)
            {
                const MaterialID chosen = slot < renderer.MaterialAssets.size() ? renderer.MaterialAssets[slot] : MaterialID{};

                // One that isn't there or doesn't import is drawn as the missing material, to be seen, so no pass leaves it out
                m_materials.push_back(chosen ? m_assets.Get(chosen) : m_assets.Get(m_defaultMaterial));
            }

            m_drawables.push_back({ &mesh, first, static_cast<uint32_t>(m_materials.size()) - first, frame.AddObject(world.Matrix), renderer.CastsShadows, handle });
        }

        RecordShadows(frame);

        for (const SceneViewInfo& view : views)
            RecordView(frame, scene, view);
    }

    void SceneRenderer::RecordView(FrameRecorder& frame, const Scene& scene, const SceneViewInfo& view)
    {
        const PassInfo& mainPass = view.Pass;

        const MaterialHandle toneMap = view.Targets ? FindMaterial(m_toneMapMaterial) : MaterialHandle::Invalid();
        const MaterialHandle outline = view.Targets && view.Outlined ? FindMaterial(m_outlineMaterial) : MaterialHandle::Invalid();

        const auto isOutlined = [&](const Drawable& drawable)
        {
            for (entt::entity ancestor = drawable.Entity; ancestor != entt::null; ancestor = scene.Entities().Get<RelationshipComponent>(ancestor).Parent)
            {
                if (ancestor == view.Outlined.GetRaw())
                    return true;
            }

            return false;
        };

        const bool anyOutlined = outline && std::ranges::any_of(m_drawables, isOutlined);
        TextureHandle outlineMask;

        if (anyOutlined)
        {
            outlineMask = m_resources.GetDepthAttachment(view.Targets->OutlineMask()).value();

            const PassInfo maskInfo{
                .Name = "Outline Mask",
                .Target = view.Targets->OutlineMask(),
                .Clear = { .Flags = ClearFlags::Depth },
                .View = mainPass.View
            };

            PassBuilder mask = frame.AddPass(maskInfo);

            for (const Drawable& drawable : m_drawables)
            {
                if (isOutlined(drawable))
                    mask.DrawMesh(*drawable.Mesh, MaterialsOf(drawable), drawable.Object, { .Variant = ShaderVariant::Depth });
            }
        }

        PassInfo sceneInfo = mainPass;
        sceneInfo.Name = "Scene";

        // Next to what the caller's pass samples
        const auto freeRead = std::find(sceneInfo.Reads.begin(), sceneInfo.Reads.end(), TextureHandle{});
        assert(freeRead != sceneInfo.Reads.end() && "The main pass reads too many textures to add the shadow atlas");
        if (freeRead != sceneInfo.Reads.end())
            *freeRead = m_shadowAtlas;

        if (toneMap)
            sceneInfo.Target = view.Targets->Hdr();

        PassBuilder pass = frame.AddPass(sceneInfo);

        for (const Drawable& drawable : m_drawables)
            pass.DrawMesh(*drawable.Mesh, MaterialsOf(drawable), drawable.Object);

        if (toneMap)
        {
            const TextureHandle hdrColor = m_resources.GetColorAttachment(view.Targets->Hdr(), 0);

            // Depth too, for a target that has it, as this draws in front of whatever is left in there
            const PassInfo toneMapInfo{
                .Name = "Tone Mapping",
                .Target = mainPass.Target,
                .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth },
                .Viewport = mainPass.Viewport,
                .Reads = { hdrColor }
            };

            // What changes every frame goes with the draw, so the material itself is never touched
            MaterialProperties properties;
            properties.SetTexture("SceneColor", hdrColor);

            if (m_toneMapping)
                properties.Set("Exposure", m_toneMapping->first).Set("ToneMapper", static_cast<float>(m_toneMapping->second));

            frame.AddPass(toneMapInfo).Draw(DrawItem{ m_screenTriangleVertices, m_screenTriangleIndices, toneMap, frame.AddProperties(properties) });
        }

        // In display colors, after the tone mapping, so that it stays the color it was set to
        if (anyOutlined)
        {
            const PassInfo outlineInfo{ .Name = "Outline", .Target = mainPass.Target, .Viewport = mainPass.Viewport, .Reads = { outlineMask } };
            const MaterialPropertiesId properties = frame.AddProperties(MaterialProperties().SetTexture("OutlineMask", outlineMask));
            frame.AddPass(outlineInfo).Draw(DrawItem{ m_screenTriangleVertices, m_screenTriangleIndices, outline, properties });
        }
    }

    void SceneRenderer::RecordShadows(FrameRecorder& frame)
    {
        if (frame.Lighting().Shadows.empty())
            return;

        // One pass for the whole atlas, so the number of shadows isn't limited by the frame's passes.
        // It clears every tile, and each view then draws into its own.
        PassBuilder pass = frame.AddPass({ .Name = "Shadows", .Target = m_shadowTarget, .Clear = { .Flags = ClearFlags::Depth } });

        for (const ShadowView& shadow : frame.Lighting().Shadows)
        {
            const ViewId view = frame.AddView({ .ViewProj = shadow.Shadow.ViewProj, .CameraPosition = shadow.Eye }, shadow.Viewport);

            for (const Drawable& drawable : m_drawables)
            {
                if (drawable.CastsShadows)
                    pass.DrawMesh(*drawable.Mesh, MaterialsOf(drawable), drawable.Object, { .Variant = ShaderVariant::Depth, .View = view });
            }
        }
    }
}
