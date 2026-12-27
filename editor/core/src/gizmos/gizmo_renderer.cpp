#include "crimson/editor/gizmos/gizmo_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>

#include <glm/gtc/constants.hpp>

#include <crimson/renderer/shader_compiler.hpp>

#include "crimson/editor/editor_resources.hpp"
#include "gizmos/projection.hpp"

namespace crimson::editor
{
    static_assert(sizeof(GizmoVertex) == 28);

    constexpr const char* kShaderPath = "shaders/S_Gizmo.hlsl";

    // Sizes in pixels at 100%
    constexpr float kLineWidth = 1.4f;
    constexpr float kFeather = 1.0f; // the soft edge that keeps lines and icons from being jagged
    constexpr float kIconSize = 24.0f;

    // How much of the alpha is left behind the scene
    constexpr float kHiddenLine = 0.28f;
    constexpr float kHiddenIcon = 0.4f;

    // How much nearer a line counts than it is, as a part of its distance, so one that lies on a surface isn't taken as
    // behind it
    constexpr float kNearer = 0.005f;

    static uint32_t Pack(const ui::Color& color, float alpha = 1.0f)
    {
        const auto byte = [](float value) { return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return byte(color.R) | (byte(color.G) << 8) | (byte(color.B) << 16) | (byte(color.A * alpha) << 24);
    }

    namespace
    {
        // Triangles in pixels, from the bottom left of the picture as clip space has it, with y up
        struct Shapes
        {
            struct Corner
            {
                glm::vec2 Position;
                float Depth = 0.0f;
                glm::vec2 Anchor; // in pixels too
            };

            GizmoGeometry& Geometry;
            glm::vec2 Size;
            float Hidden = 1.0f;

            void Add(const Corner& corner, uint32_t color)
            {
                const glm::vec2 ndc = corner.Position / Size * 2.0f - 1.0f;
                Geometry.Indices.push_back(static_cast<uint32_t>(Geometry.Vertices.size()));
                Geometry.Vertices.push_back({ { ndc, corner.Depth }, { corner.Anchor / Size, Hidden }, color });
            }

            void Quad(const Corner& a, const Corner& b, const Corner& c, const Corner& d, uint32_t ab, uint32_t cd)
            {
                Add(a, ab);
                Add(b, ab);
                Add(c, cd);
                Add(c, cd);
                Add(b, ab);
                Add(d, cd);
            }

            // A line whose ends can be at different depths, with soft edges
            void Line(const Corner& from, const Corner& to, float width, float feather, uint32_t color)
            {
                const glm::vec2 way = to.Position - from.Position;
                const float length = glm::length(way);
                if (length <= 0.0f)
                    return;

                const glm::vec2 side = glm::vec2(-way.y, way.x) / length;
                const auto beside = [&](Corner corner, float by)
                {
                    corner.Position += side * by;
                    return corner;
                };

                const float core = width * 0.5f;
                const float edge = core + feather;
                const uint32_t clear = color & 0x00FFFFFFu;

                Quad(beside(from, -core), beside(to, -core), beside(from, core), beside(to, core), color, color);
                Quad(beside(from, core), beside(to, core), beside(from, edge), beside(to, edge), color, clear);
                Quad(beside(from, -core), beside(to, -core), beside(from, -edge), beside(to, -edge), color, clear);
            }

            // A convex shape, with a soft edge
            void Fill(std::span<const glm::vec2> points, float depth, glm::vec2 anchor, float feather, uint32_t color)
            {
                glm::vec2 middle(0.0f);
                for (const glm::vec2 point : points)
                    middle += point;

                middle /= static_cast<float>(points.size());

                const uint32_t clear = color & 0x00FFFFFFu;
                const auto corner = [&](glm::vec2 position) { return Corner{ position, depth, anchor }; };
                const auto outward = [&](glm::vec2 position) { return corner(position + glm::normalize(position - middle) * feather); };

                for (size_t index = 0; index < points.size(); ++index)
                {
                    const glm::vec2 a = points[index];
                    const glm::vec2 b = points[(index + 1) % points.size()];

                    Add(corner(middle), color);
                    Add(corner(a), color);
                    Add(corner(b), color);

                    Quad(corner(a), corner(b), outward(a), outward(b), color, clear);
                }
            }
        };
    }

    static std::vector<glm::vec2> Disc(glm::vec2 center, float radius)
    {
        constexpr int kSides = 20;
        std::vector<glm::vec2> points;

        for (int side = 0; side < kSides; ++side)
        {
            const float angle = glm::two_pi<float>() * static_cast<float>(side) / kSides;
            points.push_back(center + glm::vec2(std::cos(angle), std::sin(angle)) * radius);
        }

        return points;
    }

    // The parts of an icon, each convex, in a box of 24 around the middle, with y up. They don't touch, as where two
    // overlap a faded icon would be stronger.
    static std::vector<std::vector<glm::vec2>> PartsOf(GizmoIconShape shape)
    {
        std::vector<std::vector<glm::vec2>> parts;

        switch (shape)
        {
            case GizmoIconShape::Camera:
                // The body with cut corners, and the lens beside it
                parts.push_back({ { -10, -7 }, { 2, -7 }, { 4, -5 }, { 4, 5 }, { 2, 7 }, { -10, 7 }, { -12, 5 }, { -12, -5 } });
                parts.push_back({ { 5, -2 }, { 12, -7 }, { 12, 7 }, { 5, 2 } });
                break;
            case GizmoIconShape::Sun:
                parts.push_back(Disc({ 0, 0 }, 5.5f));

                for (int ray = 0; ray < 8; ++ray)
                {
                    const float angle = glm::quarter_pi<float>() * static_cast<float>(ray);
                    const glm::vec2 way(std::cos(angle), std::sin(angle));
                    const glm::vec2 side = glm::vec2(-way.y, way.x) * 1.4f;
                    parts.push_back({ way * 8.0f - side, way * 12.0f - side, way * 12.0f + side, way * 8.0f + side });
                }
                break;
            case GizmoIconShape::Bulb:
            {
                // The glass, narrowing into its neck, and the two rings of the base
                constexpr int kSides = 20;
                std::vector<glm::vec2> glass;

                for (int side = 0; side <= kSides; ++side)
                {
                    const float angle = glm::radians(glm::mix(-40.0f, 220.0f, static_cast<float>(side) / kSides));
                    glass.push_back(glm::vec2(0.0f, 3.5f) + glm::vec2(std::cos(angle), std::sin(angle)) * 8.0f);
                }

                glass.push_back({ -3.5f, -4.5f });
                glass.push_back({ 3.5f, -4.5f });
                parts.push_back(std::move(glass));
                parts.push_back({ { -3.5f, -8 }, { 3.5f, -8 }, { 3.5f, -6 }, { -3.5f, -6 } });
                parts.push_back({ { -2, -11.5f }, { 2, -11.5f }, { 2, -9.5f }, { -2, -9.5f } });
                break;
            }
            case GizmoIconShape::Spotlight:
                // The lamp's mount and shade, with three rays under it
                parts.push_back({ { -2, 8 }, { 2, 8 }, { 2, 12 }, { -2, 12 } });
                parts.push_back({ { -9, -1 }, { 9, -1 }, { 5, 7 }, { -5, 7 } });
                parts.push_back({ { -1.3f, -11 }, { 1.3f, -11 }, { 1.3f, -4 }, { -1.3f, -4 } });
                parts.push_back({ { 4, -4.6f }, { 6.2f, -3.4f }, { 10.2f, -8.9f }, { 8, -10.1f } });
                parts.push_back({ { -4, -4.6f }, { -6.2f, -3.4f }, { -10.2f, -8.9f }, { -8, -10.1f } });
                break;
        }

        return parts;
    }

    void BuildGizmoGeometry(GizmoGeometry& geometry, const GizmoList& list, const CameraView& view, glm::uvec2 size, float scale)
    {
        geometry.Vertices.clear();
        geometry.Indices.clear();

        const glm::vec2 extent(size);
        const glm::mat4 viewProj = view.GetViewProj();

        // Only an orthographic projection has a 1 there, and it has no eye to move a point towards
        const bool orthographic = view.Projection[3][3] == 1.0f;

        const auto depthOf = [&](const glm::vec3& point)
        {
            glm::vec4 inView = view.View * glm::vec4(point, 1.0f);
            if (orthographic)
                inView.z += kNearer * 4.0f;
            else
                inView = glm::vec4(glm::vec3(inView) * (1.0f - kNearer), 1.0f);

            const glm::vec4 clip = view.Projection * inView;
            return clip.z / clip.w;
        };

        const auto pixels = [&](const glm::vec4& clip) { return (glm::vec2(clip) / clip.w * 0.5f + 0.5f) * extent; };

        Shapes shapes{ geometry, extent, kHiddenLine };

        for (const GizmoList::Line& line : list.Lines)
        {
            const glm::vec4 start = viewProj * glm::vec4(line.From, 1.0f);
            const glm::vec4 end = viewProj * glm::vec4(line.To, 1.0f);
            glm::vec4 from = start;
            glm::vec4 to = end;
            if (!ClipToNear(from, to))
                continue;

            // Where an end is in the world after the near plane cut it
            const auto worldOf = [&](const glm::vec4& clip)
            {
                const glm::vec4 way = end - start;
                const float length = glm::dot(way, way);
                return glm::mix(line.From, line.To, length > 0.0f ? glm::dot(clip - start, way) / length : 0.0f);
            };

            const glm::vec2 first = pixels(from);
            const glm::vec2 second = pixels(to);

            shapes.Line({ first, depthOf(worldOf(from)), first }, { second, depthOf(worldOf(to)), second },
                        kLineWidth * scale, kFeather * scale, Pack(line.Color));
        }

        // The farthest first, as they lie over each other
        std::vector<const GizmoList::Icon*> icons;
        for (const GizmoList::Icon& icon : list.Icons)
            icons.push_back(&icon);

        std::ranges::stable_sort(icons, std::greater{}, [&](const GizmoList::Icon* icon) { return depthOf(icon->Position); });

        shapes.Hidden = kHiddenIcon;

        for (const GizmoList::Icon* icon : icons)
        {
            const glm::vec4 clip = viewProj * glm::vec4(icon->Position, 1.0f);
            if (clip.z < 0.0f || clip.w <= 0.0f)
                continue;

            const glm::vec2 anchor = pixels(clip);
            const float depth = depthOf(icon->Position);
            const float unit = kIconSize / 24.0f * scale;
            const std::vector<std::vector<glm::vec2>> parts = PartsOf(icon->Look.Shape);

            const auto draw = [&](glm::vec2 offset, float feather, uint32_t color)
            {
                for (const std::vector<glm::vec2>& part : parts)
                {
                    std::vector<glm::vec2> points;
                    for (const glm::vec2 point : part)
                        points.push_back(anchor + offset + point * unit);

                    shapes.Fill(points, depth, anchor, feather, color);
                }
            };

            // A soft shadow under it, for it to be seen over what is light
            draw({ 0.0f, -scale }, 3.0f * scale, Pack({ 0.0f, 0.0f, 0.0f, 1.0f }, 0.45f));
            draw({ 0.0f, 0.0f }, kFeather * scale * 0.75f, Pack(icon->Look.Color));
        }
    }

    GizmoRenderer::GizmoRenderer(GpuResourceManager& gpu, std::span<const EmbeddedFile> engineResources)
        : m_gpu(gpu)
    {
        const EmbeddedFile* file = FindEmbeddedFile(GetEditorResources(), kShaderPath);
        if (!file)
            throw std::runtime_error("The gizmo shader is missing");

        const auto binary = shader_compiler::Compile("S_Gizmo.hlsl", std::string(file->Text()), {}, engineResources);
        if (!binary)
            throw std::runtime_error("The gizmo shader doesn't compile");

        m_shader = m_gpu.CreateShader(*binary);
        if (!m_shader)
            throw std::runtime_error("The gizmo shader can't be created");

        m_material = m_gpu.CreateMaterial(m_shader, MaterialSettings{ .Cull = CullMode::None }, {});
        if (!m_material)
        {
            m_gpu.DestroyShader(m_shader);
            throw std::runtime_error("The gizmo material can't be created");
        }
    }

    GizmoRenderer::~GizmoRenderer()
    {
        if (m_vertexBuffer)
            m_gpu.DestroyVertexBuffer(m_vertexBuffer);

        if (m_indexBuffer)
            m_gpu.DestroyIndexBuffer(m_indexBuffer);

        m_gpu.DestroyMaterial(m_material);
        m_gpu.DestroyShader(m_shader);
    }

    void GizmoRenderer::Record(FrameRecorder& frame, const GizmoList& list, const CameraView& view, TextureHandle color, TextureHandle depth,
                               glm::uvec2 size, float scale)
    {
        BuildGizmoGeometry(m_geometry, list, view, size, scale);
        if (m_geometry.Indices.empty())
            return;

        // A buffer that has to grow gets room to spare, so it doesn't grow again next frame
        const size_t vertexBytes = m_geometry.Vertices.size() * sizeof(GizmoVertex);
        if (vertexBytes > m_vertexCapacity)
        {
            if (m_vertexBuffer)
                m_gpu.DestroyVertexBuffer(m_vertexBuffer);

            m_vertexCapacity = vertexBytes + vertexBytes / 2;
            m_vertexBuffer = m_gpu.CreateVertexBuffer(
                { .Layout = { ShaderDataType::Float3, ShaderDataType::Float3, ShaderDataType::UByte4Norm }, .Size = m_vertexCapacity, .Usage = BufferUsage::Stream },
                nullptr);
        }

        const size_t indexBytes = m_geometry.Indices.size() * sizeof(uint32_t);
        if (indexBytes > m_indexCapacity)
        {
            if (m_indexBuffer)
                m_gpu.DestroyIndexBuffer(m_indexBuffer);

            m_indexCapacity = indexBytes + indexBytes / 2;
            m_indexBuffer = m_gpu.CreateIndexBuffer({ .Size = m_indexCapacity, .Usage = BufferUsage::Stream, .Type = IndexType::UInt32 }, nullptr);
        }

        m_gpu.UpdateVertexBuffer(m_vertexBuffer, std::as_bytes(std::span(m_geometry.Vertices)));
        m_gpu.UpdateIndexBuffer(m_indexBuffer, std::as_bytes(std::span(m_geometry.Indices)));

        PassInfo info{ .Name = "Gizmos", .Colors = { color } };
        info.Reads = { depth };
        info.Kind = PassKind::Overlay;

        frame.AddPass(info).Draw(DrawItem{
            .VertexBuffer = m_vertexBuffer,
            .IndexBuffer = m_indexBuffer,
            .Material = m_material,
            .Properties = frame.AddProperties(MaterialProperties().SetTexture("SceneDepth", depth)),
            .IndexCount = static_cast<uint32_t>(m_geometry.Indices.size())
        });
    }
}
