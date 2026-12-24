#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/material.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/renderer/frame_recorder.hpp"
#include "crimson/renderer/renderer.hpp"
#include "crimson/renderer/resource_manager.hpp"
#include "crimson/renderer/shadow_atlas.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene.hpp"
#include "crimson/scene/scene_targets.hpp"
#include "crimson/scene/tone_mapper.hpp"

namespace crimson
{
    class GpuAssets;

    // An entity that is outlined with what is under it, and the depth target of the view's size that its shape is drawn to
    struct OutlineInfo
    {
        ConstEntity Entity;
        RenderTargetHandle Mask;
    };

    // The scene seen from one place
    struct SceneViewInfo
    {
        PassInfo Pass; // with the target it ends in
        const SceneTargets* Targets = nullptr; // without them it is drawn right into the pass's target
        OutlineInfo Outline; // empty for none
    };

    // Turns a scene into the frame's lighting data and render passes
    class SceneRenderer
    {
    public:
        SceneRenderer(GpuResourceManager& resources, Renderer& renderer, GpuAssets& assets, const AssetDatabase& database, ShadowAtlasSettings atlas = {});
        ~SceneRenderer();

        SceneRenderer(const SceneRenderer&) = delete;
        SceneRenderer& operator=(const SceneRenderer&) = delete;

        // Enables outlines in views that ask for one. The outline material samples the outlined meshes' depth from its
        // OutlineMask texture, which is 1 where there are none.
        void SetOutlineMaterial(MaterialID outline);

        // Enables rendering views with targets to their HDR target, which the material maps to the view's pass target.
        // The material samples the scene from its SceneColor texture. That target then needs no depth buffer.
        void SetToneMapMaterial(MaterialID material);

        // The exposure and tone mapper the tone map draw is given, so it is cheap to call every frame.
        void SetToneMapping(float exposure, ToneMapper mapper);

        [[nodiscard]] TextureHandle GetShadowAtlas() const { return m_shadowAtlas; }

        // Fills the frame's lighting, call before Record
        void BuildLighting(const Scene& scene, FrameLighting& lighting);

        // Records one shadow pass that draws every shadow view of the frame's lighting into its tile of the atlas, if there
        // are any, then each view's main pass, tone mapping and outline. Nothing without views.
        // The main pass is named "Scene", and samples the shadow atlas besides what the view's pass lists in Reads.
        // Clear colors are in linear light when tone mapping is enabled.
        // A view's outlined entity and its children get an outline, if it has a mask for it and outlines are enabled.
        // Looks up each renderer's mesh and materials, and the tone map and outline materials, so changes to them show.
        void Record(FrameRecorder& frame, const Scene& scene, std::span<const SceneViewInfo> views);
    private:
        // The materials of a drawable are m_materials[FirstMaterial, FirstMaterial + MaterialCount), as offsets since the vector grows meanwhile
        struct Drawable
        {
            const GpuMesh* Mesh = nullptr; // as GpuAssets has it, until its next Sync
            uint32_t FirstMaterial = 0;
            uint32_t MaterialCount = 0;
            ObjectId Object;
            bool CastsShadows = false;
            entt::entity Entity = entt::null;
        };

        // The material of the id, or none if it isn't there
        [[nodiscard]] MaterialHandle FindMaterial(MaterialID id) const;

        void CreateScreenTriangle();
        void RecordShadows(FrameRecorder& frame);
        void RecordView(FrameRecorder& frame, const Scene& scene, const SceneViewInfo& view);

        [[nodiscard]] std::span<const MaterialHandle> MaterialsOf(const Drawable& drawable) const
        {
            return std::span(m_materials).subspan(drawable.FirstMaterial, drawable.MaterialCount);
        }

        GpuResourceManager& m_resources;
        Renderer& m_renderer;
        GpuAssets& m_assets;
        ShadowAtlasSettings m_atlas;
        RenderTargetHandle m_shadowTarget;
        TextureHandle m_shadowAtlas;

        // Held by id, and looked up every frame, so they follow the material being made again
        MaterialID m_toneMapMaterial;
        std::optional<std::pair<float, ToneMapper>> m_toneMapping; // as last set, written with every tone map draw

        MaterialID m_outlineMaterial;
        VertexBufferHandle m_screenTriangleVertices;
        IndexBufferHandle m_screenTriangleIndices;

        std::vector<Drawable> m_drawables;
        std::vector<MaterialHandle> m_materials; // every drawable's, one per slot of its mesh
        MaterialID m_defaultMaterial; // what an empty slot draws
        bool m_atlasFullLogged = false;
    };
}
