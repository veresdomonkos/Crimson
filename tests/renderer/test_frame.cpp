#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <chrono>
#include <limits>
#include <map>
#include <optional>
#include <type_traits>
#include <string_view>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include <crimson/renderer/draw_sort.hpp>
#include <crimson/renderer/frame_gpu_data.hpp>
#include <crimson/renderer/frame_recorder.hpp>
#include <crimson/renderer/frame_validation.hpp>

#include "crimson/renderer/draw_material.hpp"
#include "support/log_counter.hpp"

using namespace crimson;
using crimson::tests::LogCounter;

namespace
{
    constexpr MaterialHandle kMaterial{ 1, 1 };
    constexpr MaterialHandle kOverride{ 2, 1 };

    // BuildDrawOrder only needs something with GetMaterial, so no real resource manager is involved
    struct FakeMaterial
    {
        ShaderHandle Shader;
        MaterialSettings Settings;
    };

    struct FakeMaterials
    {
        std::vector<FakeMaterial> Materials;

        [[nodiscard]] const FakeMaterial& GetMaterial(MaterialHandle handle) const { return Materials[handle.GetIndex()]; }
    };

    DrawItem MakeDraw(uint32_t material, uint32_t vertexBuffer = 0)
    {
        return DrawItem{ .VertexBuffer = VertexBufferHandle{ vertexBuffer, 1 }, .Material = MaterialHandle{ material, 1 } };
    }

    std::vector<uint32_t> DrawOrder(const std::vector<DrawItem>& draws, const FakeMaterials& materials, PassKind kind = PassKind::Scene)
    {
        std::vector<DrawSortEntry> order;
        BuildDrawOrder(std::span<const DrawItem>(draws), materials, order, kind);

        std::vector<uint32_t> indices;
        for (const DrawSortEntry& entry : order)
            indices.push_back(entry.Index);
        return indices;
    }

    // The textures there are, for the validation
    struct FakeTextures
    {
        std::map<uint64_t, PassTexture> Textures;

        TextureHandle Add(TextureUsage usage, uint32_t size = 64, bool isBackBuffer = false)
        {
            const TextureHandle handle{ static_cast<uint32_t>(Textures.size()) + 1, 1 };
            Textures[handle.GetRaw()] = { TextureInfo{ .Width = size, .Height = size, .Usage = usage }, isBackBuffer };
            return handle;
        }

        [[nodiscard]] std::optional<PassTexture> operator()(TextureHandle handle) const
        {
            const auto found = Textures.find(handle.GetRaw());
            return found != Textures.end() ? std::optional(found->second) : std::nullopt;
        }
    };
}

TEST_CASE("A pass keeps what it was added with", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);

    constexpr TextureHandle depth{ 9, 1 };
    const PassBuilder pass = frame.AddPass({ .Name = "Shadows", .Depth = depth, .Clear = { .Flags = ClearFlags::Depth } });

    CHECK(pass.GetInfo().Depth == depth);
    CHECK(pass.GetInfo().Clear.Flags == ClearFlags::Depth);

    CHECK(packet.GetPasses().size() >= 1);
    CHECK(std::string_view(packet.GetPasses()[0].GetInfo().Name) == "Shadows");
}

TEST_CASE("A pass builder stays valid while more passes are added", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);

    PassBuilder first = frame.AddPass({});

    // Enough to make the list of passes grow and move
    for (int i = 0; i < 20; ++i)
        frame.AddPass({}).Draw(DrawItem{ .Material = kOverride });

    first.Draw(DrawItem{ .Material = kMaterial });

    REQUIRE(packet.GetPasses()[0].GetDraws().size() == 1);
    CHECK(packet.GetPasses()[0].GetDraws()[0].Material == kMaterial);
}

TEST_CASE("A draw without a material is left out", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);
    PassBuilder pass = frame.AddPass({});

    pass.Draw(DrawItem{ .Material = MaterialHandle::Invalid() });
    CHECK(pass.GetDraws().empty());

    pass.Draw(DrawItem{ .Material = kMaterial });
    CHECK(pass.GetDraws().size() == 1);
}

TEST_CASE("A draw of 0 indices is left out, and one without a count is not", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);
    PassBuilder pass = frame.AddPass({});

    pass.Draw(DrawItem{ .Material = kMaterial, .IndexCount = 0 });
    CHECK(pass.GetDraws().empty());

    pass.Draw(DrawItem{ .Material = kMaterial });
    REQUIRE(pass.GetDraws().size() == 1);
    CHECK_FALSE(pass.GetDraws()[0].IndexCount.has_value());
}

TEST_CASE("A draw without a count takes the rest of the index buffer", "[frame]")
{
    CHECK(DrawItem{}.CountIndices(6) == 6);
    CHECK(DrawItem{ .FirstIndex = 3 }.CountIndices(6) == 3);
    CHECK(DrawItem{ .FirstIndex = 9 }.CountIndices(6) == 0);
    CHECK(DrawItem{ .FirstIndex = 3, .IndexCount = 2 }.CountIndices(6) == 2);
}

TEST_CASE("Drawing a mesh makes one draw per submesh", "[frame]")
{
    GpuMesh mesh;
    const std::array materials = { kMaterial, MaterialHandle::Invalid() };
    mesh.SubMeshes = { { .FirstIndex = 0, .IndexCount = 3, .MaterialSlot = 0 }, { .FirstIndex = 3, .IndexCount = 6, .MaterialSlot = 1 } };

    FramePacket packet;
    FrameRecorder frame(packet);
    PassBuilder pass = frame.AddPass({});

    SECTION("Each with its own material, and the one that failed to load is skipped")
    {
        const ObjectId object = frame.AddObject(glm::mat4(1.0f));
        pass.DrawMesh(mesh, materials, object);

        REQUIRE(pass.GetDraws().size() == 1);
        CHECK(pass.GetDraws()[0].Material == kMaterial);
        CHECK(pass.GetDraws()[0].IndexCount == 3);
        CHECK(pass.GetDraws()[0].Object == object);
        CHECK(pass.GetDraws()[0].Variant == ShaderVariant::Main);
    }

    SECTION("A slot past the materials is skipped")
    {
        pass.DrawMesh(mesh, std::span(materials).first(1));

        REQUIRE(pass.GetDraws().size() == 1);
        CHECK(pass.GetDraws()[0].IndexCount == 3);

        pass.DrawMesh(mesh, {});
        CHECK(pass.GetDraws().size() == 1);
    }

    SECTION("An override replaces all of them")
    {
        pass.DrawMesh(mesh, materials, {}, { .MaterialOverride = kOverride });

        REQUIRE(pass.GetDraws().size() == 2);
        CHECK(pass.GetDraws()[0].Material == kOverride);
        CHECK(pass.GetDraws()[1].Material == kOverride);
    }

    SECTION("A depth pass keeps each one's own material, in its depth version")
    {
        pass.DrawMesh(mesh, materials, {}, { .Variant = ShaderVariant::Depth });

        REQUIRE(pass.GetDraws().size() == 1);
        CHECK(pass.GetDraws()[0].Material == kMaterial);
        CHECK(pass.GetDraws()[0].Variant == ShaderVariant::Depth);
    }
}

TEST_CASE("Frame ids are none by default, and each kind is its own type", "[frame]")
{
    static_assert(!std::is_convertible_v<ObjectId, ViewId>);
    static_assert(!std::is_convertible_v<ViewId, ObjectId>);
    static_assert(!std::is_convertible_v<uint32_t, ObjectId>);

    CHECK_FALSE(ObjectId{}.IsValid());
    CHECK_FALSE(ViewId{}.IsValid());
    CHECK(ObjectId{ 3 }.Index() == 3);

    FrameTable<ObjectTag, int> table;
    CHECK_FALSE(table.Contains(ObjectId{}));

    const ObjectId first = table.Add(10);
    const ObjectId second = table.Add(20);
    const ObjectId third = table.Add(30);

    CHECK(first.Index() == 0);
    CHECK(second.Index() == 1);
    CHECK(third.Index() == 2);
    CHECK(table.Get(second) == 20);
    CHECK(table.Size() == 3);

    const std::span<const int> all = table.All();
    REQUIRE(all.size() == 3);
    CHECK(all[0] == 10);
    CHECK(all[2] == 30);

    CHECK(table.Contains(third));
    CHECK_FALSE(table.Contains(ObjectId{ 3 }));

    table.Clear();
    CHECK(table.Size() == 0);
    CHECK_FALSE(table.Contains(first));
    CHECK(table.Add(40).Index() == 0);
}

TEST_CASE("A draw without an object uses the identity", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);

    const glm::mat4 moved = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f));

    // The identity is the first object, so it is index 0 of what is uploaded
    CHECK(packet.IdentityObject().Index() == 0);
    CHECK(frame.AddObject(moved).Index() == 1);
    CHECK(frame.AddObject(moved).Index() == 2);

    REQUIRE(packet.GetObjects().size() == 3);
    CHECK(packet.GetObjects()[0].Transform == glm::mat4(1.0f));
    CHECK(packet.GetObjects()[1].Transform == moved);

    PassBuilder pass = frame.AddPass({});
    pass.Draw(DrawItem{ .Material = kMaterial });
    pass.Draw(DrawItem{ .Material = kMaterial, .Object = ObjectId{ 1 } });

    REQUIRE(pass.GetDraws().size() == 2);
    CHECK(pass.GetDraws()[0].Object == packet.IdentityObject());
    CHECK(pass.GetDraws()[1].Object == ObjectId{ 1 });

    // The identity is the first again after a reset
    packet.Reset();
    CHECK(packet.IdentityObject().Index() == 0);
    CHECK(frame.AddObject(moved).Index() == 1);
}

TEST_CASE("Resetting a packet leaves it empty for the next frame", "[frame]")
{
    FramePacket packet;

    {
        FrameRecorder frame(packet);
        frame.AddPass({}).Draw(DrawItem{ .Material = kMaterial });
        frame.AddObject(glm::mat4(1.0f));
        frame.Lighting().Lights.push_back({});
    }

    packet.Reset();

    CHECK(packet.GetPasses().empty());
    CHECK(packet.GetObjects().size() == 1);
    CHECK(packet.GetLighting().Lights.empty());

    SECTION("A reused pass doesn't keep the last frame's draws")
    {
        FrameRecorder frame(packet);
        CHECK(frame.AddPass({}).GetDraws().empty());
    }
}

TEST_CASE("The renderer hands out its packets in turn, emptied", "[frame]")
{
    FramePacketRing<2> ring;

    FramePacket& first = ring.Next();
    FramePacket& second = ring.Next();

    CHECK(&first != &second);
    CHECK(&ring.Next() == &first);
}

TEST_CASE("A recorder can't be used once it was moved from", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);
    CHECK(frame.IsValid());

    const FrameRecorder submitted = std::move(frame);
    CHECK(submitted.IsValid());
    CHECK_FALSE(frame.IsValid()); // NOLINT(bugprone-use-after-move): that's what is being checked
}

TEST_CASE("A surface that is presented twice is shown once", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);
    CHECK(packet.GetPresents().empty());

    const Surface first(SurfaceHandle{ 1, 1 }, TextureHandle{ 5, 1 });
    const Surface second(SurfaceHandle{ 2, 1 }, TextureHandle{ 6, 1 });

    CHECK(frame.Present(first, { 320, 240 }, VSync::Off) == TextureHandle{ 5, 1 });
    CHECK(frame.Present(second, { 64, 64 }, VSync::On) == TextureHandle{ 6, 1 });
    CHECK(frame.Present(first, { 320, 240 }, VSync::Off) == TextureHandle{ 5, 1 });

    REQUIRE(packet.GetPresents().size() == 2);
    CHECK(packet.GetPresents()[0].Handle == first.Handle());
    CHECK(packet.GetPresents()[0].Size == glm::uvec2(320, 240));
    CHECK(packet.GetPresents()[0].VSync == VSync::Off);
    CHECK(packet.GetPresents()[1].Handle == second.Handle());
    CHECK(packet.GetPresents()[1].VSync == VSync::On);

    // The next frame presents what it asks for
    packet.Reset();
    CHECK(packet.GetPresents().empty());
}

TEST_CASE("A back buffer counts as drawn to by a pass that isn't skipped", "[frame]")
{
    FakeTextures textures;
    const TextureHandle backBuffer = textures.Add(TextureUsage::ColorAttachment, 64, true);
    const TextureHandle depth = textures.Add(TextureUsage::DepthStencilAttachment);

    FramePacket packet;
    FrameRecorder frame(packet);

    frame.AddPass({ .Colors = { backBuffer }, .Depth = depth });
    CHECK_FALSE(IsDrawnTo(packet.GetPasses(), backBuffer, textures));

    frame.AddPass({ .Colors = { backBuffer } });
    CHECK(IsDrawnTo(packet.GetPasses(), backBuffer, textures));
}

TEST_CASE("Validation finds passes that sample what they shouldn't", "[frame]")
{
    FakeTextures textures;
    const TextureHandle shadowAtlas = textures.Add(TextureUsage::DepthStencilAttachment | TextureUsage::Sampled);
    const TextureHandle sceneColor = textures.Add(TextureUsage::ColorAttachment | TextureUsage::Sampled);
    const TextureHandle sceneMotion = textures.Add(TextureUsage::ColorAttachment | TextureUsage::Sampled);
    const TextureHandle sceneDepth = textures.Add(TextureUsage::DepthStencilAttachment | TextureUsage::Sampled);
    const TextureHandle picture = textures.Add(TextureUsage::Sampled);
    const TextureHandle backBuffer = textures.Add(TextureUsage::ColorAttachment, 64, true);

    const PassInfo shadows{ .Name = "Shadows", .Depth = shadowAtlas };
    PassInfo scene{ .Name = "Scene", .Colors = { sceneColor, sceneMotion }, .Depth = sceneDepth };

    FramePacket packet;
    FrameRecorder frame(packet);
    std::vector<PassProblem> problems;

    SECTION("Nothing wrong with sampling what an earlier pass wrote, or something no pass writes")
    {
        scene.Reads = { shadowAtlas, picture };
        frame.AddPass(shadows);
        frame.AddPass(scene);
        frame.AddPass({ .Name = "Tone Mapping", .Colors = { backBuffer }, .Reads = { sceneColor } });

        FindPassProblems(packet.GetPasses(), textures, problems);
        CHECK(problems.empty());
    }

    SECTION("Sampling a texture the pass draws to")
    {
        const TextureHandle own = GENERATE_COPY(sceneColor, sceneMotion, sceneDepth);
        scene.Reads = { own };
        frame.AddPass(scene);

        FindPassProblems(packet.GetPasses(), textures, problems);
        REQUIRE(problems.size() == 1);
        CHECK(problems[0] == PassProblem{ 0, own, PassProblemKind::ReadsOwnTarget, 0 });
    }

    SECTION("Sampling something before the pass that writes it")
    {
        const TextureHandle early = GENERATE_COPY(sceneColor, sceneMotion, sceneDepth);
        frame.AddPass({ .Name = "Tone Mapping", .Colors = { backBuffer }, .Reads = { early } });
        frame.AddPass(scene);

        FindPassProblems(packet.GetPasses(), textures, problems);
        REQUIRE(problems.size() == 1);
        CHECK(problems[0] == PassProblem{ 0, early, PassProblemKind::ReadBeforeWrite, 1 });
    }

    SECTION("Nothing wrong with sampling what an earlier pass wrote, when a later one writes it again")
    {
        scene.Reads = { shadowAtlas };
        frame.AddPass(shadows);
        frame.AddPass(scene);
        frame.AddPass({ .Name = "More shadows", .Depth = shadowAtlas });

        FindPassProblems(packet.GetPasses(), textures, problems);
        CHECK(problems.empty());
    }
}

TEST_CASE("Validation finds passes that can't be drawn", "[frame]")
{
    FakeTextures textures;
    const TextureHandle color = textures.Add(TextureUsage::ColorAttachment);
    const TextureHandle otherColor = textures.Add(TextureUsage::ColorAttachment);
    const TextureHandle smallColor = textures.Add(TextureUsage::ColorAttachment, 32);
    const TextureHandle depth = textures.Add(TextureUsage::DepthStencilAttachment);
    const TextureHandle smallDepth = textures.Add(TextureUsage::DepthStencilAttachment, 32);
    const TextureHandle backBuffer = textures.Add(TextureUsage::ColorAttachment, 64, true);
    constexpr TextureHandle kDestroyed{ 99, 1 };
    const TextureHandle mipped = textures.Add(TextureUsage::ColorAttachment);
    textures.Textures[mipped.GetRaw()].Info.MipLevels = 4;

    const auto find = [&](const PassInfo& info) { return FindAttachmentProblem(info, textures); };

    SECTION("Nothing wrong with colors, a depth or both, and the back buffer on its own")
    {
        CHECK(find({ .Colors = { color } }) == std::nullopt);
        CHECK(find({ .Depth = depth }) == std::nullopt);
        CHECK(find({ .Colors = { color, otherColor }, .Depth = depth }) == std::nullopt);
        CHECK(find({ .Colors = { backBuffer } }) == std::nullopt);
    }

    SECTION("Nothing wrong with an empty color before or between others")
    {
        CHECK(find({ .Colors = { TextureHandle{}, color } }) == std::nullopt);
        CHECK(find({ .Colors = { color, TextureHandle{}, otherColor } }) == std::nullopt);
    }

    SECTION("What is wrong")
    {
        CHECK(find({}) == PassProblemKind::NoAttachment);

        CHECK(find({ .Colors = { color, kDestroyed } }) == PassProblemKind::DeadAttachment);
        CHECK(find({ .Colors = { color }, .Depth = kDestroyed }) == PassProblemKind::DeadAttachment);

        CHECK(find({ .Colors = { depth } }) == PassProblemKind::NotAttachable);
        CHECK(find({ .Depth = color }) == PassProblemKind::NotAttachable);
        CHECK(find({ .Colors = { mipped } }) == PassProblemKind::NotAttachable);

        CHECK(find({ .Colors = { backBuffer }, .Depth = depth }) == PassProblemKind::BackBufferNotAlone);
        CHECK(find({ .Colors = { color, backBuffer } }) == PassProblemKind::BackBufferNotAlone);
        CHECK(find({ .Colors = { TextureHandle{}, backBuffer } }) == PassProblemKind::BackBufferNotAlone);

        CHECK(find({ .Colors = { color, otherColor, color } }) == PassProblemKind::AttachedTwice);

        CHECK(find({ .Colors = { color, smallColor } }) == PassProblemKind::SizesDiffer);
        CHECK(find({ .Colors = { color }, .Depth = smallDepth }) == PassProblemKind::SizesDiffer);
    }

    SECTION("It is reported once for the pass, and what it samples isn't looked at")
    {
        FramePacket packet;
        FrameRecorder frame(packet);
        frame.AddPass({ .Colors = { color } });
        frame.AddPass({ .Colors = { kDestroyed }, .Reads = { color } });

        std::vector<PassProblem> problems;
        FindPassProblems(packet.GetPasses(), textures, problems);
        REQUIRE(problems.size() == 1);
        CHECK(problems[0] == PassProblem{ 1, {}, PassProblemKind::DeadAttachment, 1 });
    }
}

TEST_CASE("Opaque draws are grouped to rebind as little as possible", "[draw sort]")
{
    FakeMaterials materials;
    materials.Materials = {
        { ShaderHandle{ 2, 1 }, {} },
        { ShaderHandle{ 1, 1 }, {} },
        { ShaderHandle{ 2, 1 }, {} }
    };

    SECTION("By shader first")
    {
        const std::vector<DrawItem> draws = { MakeDraw(0), MakeDraw(1), MakeDraw(2) };
        CHECK(DrawOrder(draws, materials) == std::vector<uint32_t>{ 1, 0, 2 });
    }

    SECTION("Then by material, then by vertex buffer")
    {
        const std::vector<DrawItem> draws = { MakeDraw(2, 1), MakeDraw(0, 5), MakeDraw(2, 0), MakeDraw(0, 1) };
        CHECK(DrawOrder(draws, materials) == std::vector<uint32_t>{ 3, 1, 2, 0 });
    }

    SECTION("Identical draws keep their order")
    {
        const std::vector<DrawItem> draws = { MakeDraw(0), MakeDraw(0), MakeDraw(0) };
        CHECK(DrawOrder(draws, materials) == std::vector<uint32_t>{ 0, 1, 2 });
    }
}

TEST_CASE("Transparent draws come after opaque ones, farthest first", "[draw sort]")
{
    FakeMaterials materials;
    materials.Materials = {
        { ShaderHandle{ 3, 1 }, {} },
        { ShaderHandle{ 1, 1 }, { .RenderMode = MaterialRenderMode::Transparent } },
        { ShaderHandle{ 2, 1 }, { .RenderMode = MaterialRenderMode::Transparent } }
    };

    const auto at = [](uint32_t material, float depth)
    {
        DrawItem draw = MakeDraw(material);
        draw.SortDepth = depth;
        return draw;
    };

    SECTION("Whatever their material")
    {
        const std::vector<DrawItem> draws = { at(2, 1.0f), at(1, 4.0f), at(0, 9.0f), at(2, 16.0f) };
        CHECK(DrawOrder(draws, materials) == std::vector<uint32_t>{ 2, 3, 1, 0 });
    }

    SECTION("At the same depth, in the order they were submitted")
    {
        const std::vector<DrawItem> draws = { MakeDraw(2), MakeDraw(1), MakeDraw(0), MakeDraw(2) };
        CHECK(DrawOrder(draws, materials) == std::vector<uint32_t>{ 2, 0, 1, 3 });
    }

    SECTION("A depth that isn't a distance counts as 0")
    {
        const std::vector<DrawItem> draws = { at(1, -5.0f), at(1, 2.0f), at(1, std::numeric_limits<float>::quiet_NaN()) };
        CHECK(DrawOrder(draws, materials) == std::vector<uint32_t>{ 1, 0, 2 });
    }
}

TEST_CASE("A transparent material's depth version sorts like an opaque one", "[draw sort]")
{
    FakeMaterials materials;
    materials.Materials = {
        { ShaderHandle{ 2, 1 }, {} },
        { ShaderHandle{ 1, 1 }, { .RenderMode = MaterialRenderMode::Transparent } }
    };

    DrawItem transparent = MakeDraw(1);
    transparent.Variant = ShaderVariant::Depth;
    DrawItem opaque = MakeDraw(0);
    opaque.Variant = ShaderVariant::Depth;

    // Grouped by shader, so the transparent material's lower shader id goes first
    const std::vector<DrawItem> draws = { opaque, transparent };
    CHECK(DrawOrder(draws, materials) == std::vector<uint32_t>{ 1, 0 });
}

TEST_CASE("A mesh's draws sort by the distance from the camera to its center", "[frame]")
{
    GpuMesh mesh;
    const std::array materials = { kMaterial, kOverride };
    mesh.SubMeshes = { { .IndexCount = 3, .MaterialSlot = 0 }, { .IndexCount = 3, .MaterialSlot = 1 } };
    mesh.Bounds = { glm::vec3(-1.0f), glm::vec3(3.0f) }; // centered on (1, 1, 1)

    FramePacket packet;
    FrameRecorder frame(packet);

    const ObjectId object = frame.AddObject(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -2.0f)));
    PassBuilder pass = frame.AddPass({ .View = { .CameraPosition = glm::vec3(1.0f, 1.0f, 2.0f) } });
    pass.DrawMesh(mesh, materials, object);

    // The center ends up at (1, 1, -1), 3 away from the camera
    REQUIRE(pass.GetDraws().size() == 2);
    CHECK(pass.GetDraws()[0].SortDepth == 9.0f);
    CHECK(pass.GetDraws()[1].SortDepth == 9.0f);
}

TEST_CASE("A draw uses its pass's view unless it names one", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);

    const ViewData camera{ .ViewProj = glm::mat4(2.0f), .CameraPosition = glm::vec3(1.0f, 2.0f, 3.0f) };
    const RenderRect tile{ 64, 128, 32, 32 };

    PassBuilder first = frame.AddPass({});
    PassBuilder second = frame.AddPass({ .View = camera });
    const ViewId extra = frame.AddView({ .ViewProj = glm::mat4(3.0f) }, tile);

    second.Draw(DrawItem{ .Material = kMaterial });
    second.Draw(DrawItem{ .Material = kMaterial, .View = extra });
    second.Draw(DrawItem{ .Material = kMaterial });
    first.Draw(DrawItem{ .Material = kMaterial });

    const std::span<const PassRecord> passes = packet.GetPasses();
    const std::span<const FrameView> views = packet.GetViews();

    // One for each pass and the one that was added
    REQUIRE(views.size() == 3);
    CHECK(passes[0].GetView() != passes[1].GetView());

    // The pass's view is the camera it was added with, and covers the pass's area
    CHECK(views[passes[1].GetView().Index()].View.ViewProj == camera.ViewProj);
    CHECK(views[passes[1].GetView().Index()].View.CameraPosition == camera.CameraPosition);
    CHECK_FALSE(views[passes[1].GetView().Index()].Viewport);

    REQUIRE(views[extra.Index()].Viewport);
    CHECK(views[extra.Index()].Viewport->X == tile.X);
    CHECK(views[extra.Index()].Viewport->Y == tile.Y);
    CHECK(views[extra.Index()].Viewport->Width == tile.Width);
    CHECK(views[extra.Index()].Viewport->Height == tile.Height);

    // Naming a view is for that draw only, the next one is back to the pass's
    REQUIRE(second.GetDraws().size() == 3);
    CHECK(second.GetDraws()[0].View == passes[1].GetView());
    CHECK(second.GetDraws()[1].View == extra);
    CHECK(second.GetDraws()[2].View == passes[1].GetView());

    REQUIRE(first.GetDraws().size() == 1);
    CHECK(first.GetDraws()[0].View == passes[0].GetView());
}

TEST_CASE("A mesh drawn with a view of its own sorts by the distance from that view", "[frame]")
{
    GpuMesh mesh;
    const std::array materials = { kMaterial };
    mesh.SubMeshes = { { .IndexCount = 3, .MaterialSlot = 0 } };
    mesh.Bounds = { glm::vec3(-1.0f), glm::vec3(1.0f) };

    FramePacket packet;
    FrameRecorder frame(packet);

    PassBuilder pass = frame.AddPass({ .View = { .CameraPosition = glm::vec3(0.0f, 0.0f, 2.0f) } });
    const ViewId far = frame.AddView({ .CameraPosition = glm::vec3(0.0f, 0.0f, 5.0f) });

    pass.DrawMesh(mesh, materials);
    pass.DrawMesh(mesh, materials, {}, { .View = far });

    REQUIRE(pass.GetDraws().size() == 2);
    CHECK(pass.GetDraws()[0].SortDepth == 4.0f);
    CHECK(pass.GetDraws()[1].SortDepth == 25.0f);
    CHECK(pass.GetDraws()[1].View == far);
}

TEST_CASE("The frame's views are uploaded in the order they were added", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);

    frame.AddPass({ .View = { .ViewProj = glm::mat4(2.0f), .CameraPosition = glm::vec3(1.0f, 2.0f, 3.0f) } });
    frame.AddView({ .ViewProj = glm::mat4(3.0f) });

    FrameGpuData data;
    data.Build(FrameLighting{}, packet.GetViews(), FrameTime{});

    REQUIRE(data.Views.size() == 2);
    CHECK(data.Views[0].ViewProj == glm::mat4(2.0f));
    CHECK(data.Views[0].CameraPosition == glm::vec4(1.0f, 2.0f, 3.0f, 0.0f));
    CHECK(data.Views[1].ViewProj == glm::mat4(3.0f));

    // Nothing is left over for the next frame
    packet.Reset();
    CHECK(packet.GetViews().empty());
}

TEST_CASE("A view's area is clipped to its pass's", "[frame]")
{
    const RenderRect passArea{ 0, 0, 512, 512 };

    const auto equal = [](const RenderRect& a, const RenderRect& b)
    {
        return a.X == b.X && a.Y == b.Y && a.Width == b.Width && a.Height == b.Height;
    };

    SECTION("A view without a viewport has the whole pass")
    {
        CHECK(equal(ViewArea(FrameView{}, passArea), passArea));
    }

    SECTION("A viewport inside the pass stays as it is")
    {
        const RenderRect tile{ 256, 128, 128, 128 };
        CHECK(equal(ViewArea(FrameView{ .Viewport = tile }, passArea), tile));
    }

    SECTION("A viewport across the pass's edge keeps only its part inside")
    {
        CHECK(equal(ViewArea(FrameView{ .Viewport = RenderRect{ 448, -64, 128, 128 } }, passArea), RenderRect{ 448, 0, 64, 64 }));
    }

    SECTION("A viewport outside the pass is empty")
    {
        CHECK(IsEmpty(ViewArea(FrameView{ .Viewport = RenderRect{ 1024, 0, 512, 512 } }, passArea)));
        CHECK(IsEmpty(ViewArea(FrameView{ .Viewport = RenderRect{ 512, 0, 64, 64 } }, passArea)));
    }
}

TEST_CASE("The frame clock starts at 0 and counts the time between frames", "[frame]")
{
    using namespace std::chrono_literals;

    FrameClock clock;
    const auto start = std::chrono::steady_clock::now();

    CHECK(clock.Tick(start) == FrameTime{ 0.0f, 0.0f });
    CHECK(clock.Tick(start + 500ms) == FrameTime{ 0.5f, 0.5f });
    CHECK(clock.Tick(start + 750ms) == FrameTime{ 0.75f, 0.25f });
}

TEST_CASE("The frame block carries the frame's time", "[frame]")
{
    FrameGpuData data;
    data.Build(FrameLighting{}, {}, FrameTime{ 2.5f, 0.125f });

    CHECK(data.Block.Time == 2.5f);
    CHECK(data.Block.DeltaTime == 0.125f);
}

TEST_CASE("An overlay pass keeps its draws in the order they were recorded", "[draw sort]")
{
    FakeMaterials materials;
    materials.Materials = {
        { ShaderHandle{ 3, 1 }, {} },
        { ShaderHandle{ 1, 1 }, { .RenderMode = MaterialRenderMode::Transparent } },
        { ShaderHandle{ 2, 1 }, {} }
    };

    const auto at = [](uint32_t material, float depth)
    {
        DrawItem draw = MakeDraw(material);
        draw.SortDepth = depth;
        return draw;
    };

    // A scene pass would draw the opaque ones first, grouped by shader, and the transparent one last
    const std::vector<DrawItem> draws = { at(1, 4.0f), at(0, 1.0f), at(2, 9.0f), at(1, 16.0f), at(0, 1.0f) };

    CHECK(DrawOrder(draws, materials, PassKind::Scene) != std::vector<uint32_t>{ 0, 1, 2, 3, 4 });
    CHECK(DrawOrder(draws, materials, PassKind::Overlay) == std::vector<uint32_t>{ 0, 1, 2, 3, 4 });
}

namespace
{
    template <typename T>
    T ReadValue(std::span<const std::byte> bytes, uint32_t offset)
    {
        T value;
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
        return value;
    }
}

TEST_CASE("Material properties are kept for the frame, by id", "[frame]")
{
    FramePacket packet;
    FrameRecorder frame(packet);

    const TextureHandle texture{ 7, 1 };

    SECTION("A property is named by the id of its name")
    {
        CHECK(PropertyId("Color") == PropertyId("Color"));
        CHECK_FALSE(PropertyId("Color") == PropertyId("Colour"));
    }

    SECTION("None is the default, and the ids count up")
    {
        static_assert(!std::is_convertible_v<MaterialPropertiesId, ObjectId>);

        CHECK_FALSE(MaterialPropertiesId{}.IsValid());
        CHECK_FALSE(frame.AddProperties(MaterialProperties()).IsValid());

        const MaterialPropertiesId first = frame.AddProperties(MaterialProperties().Set("Color", glm::vec4(1.0f, 0.5f, 0.25f, 1.0f)).SetTexture("Albedo", texture));
        const MaterialPropertiesId second = frame.AddProperties(MaterialProperties().Set("Tint", 2.0f));

        CHECK(first.Index() == 0);
        CHECK(second.Index() == 1);

        // The entries and bytes read back as given, with the offsets relative to their own properties
        const auto entries = packet.GetPropertyEntries(first);
        REQUIRE(entries.size() == 2);
        CHECK(entries[0].Id == PropertyId("Color"));
        CHECK(entries[0].Size == sizeof(glm::vec4));
        CHECK(ReadValue<glm::vec4>(packet.GetPropertyBytes(first), entries[0].Offset) == glm::vec4(1.0f, 0.5f, 0.25f, 1.0f));
        CHECK(entries[1].Id == PropertyId("Albedo"));
        CHECK(entries[1].Texture == texture);
        CHECK(entries[1].Size == 0);

        const auto others = packet.GetPropertyEntries(second);
        REQUIRE(others.size() == 1);
        CHECK(others[0].Offset == 0);
        CHECK(packet.GetPropertyBytes(second).size() == sizeof(float));
        CHECK(ReadValue<float>(packet.GetPropertyBytes(second), others[0].Offset) == 2.0f);
    }

    SECTION("Setting an id again keeps the last value")
    {
        MaterialProperties properties;
        properties.Set("A", 1.0f).Set("B", 2.0f).Set("A", 3.0f);

        REQUIRE(properties.Entries().size() == 2);
        REQUIRE(properties.Bytes().size() == 2 * sizeof(float));

        for (const MaterialPropertyEntry& entry : properties.Entries())
        {
            const float value = ReadValue<float>(properties.Bytes(), entry.Offset);
            CHECK(value == (entry.Id == PropertyId("A") ? 3.0f : 2.0f));
        }

        // A texture replaces a value of the same id
        properties.SetTexture("A", texture);
        REQUIRE(properties.Entries().size() == 2);
        CHECK(properties.Bytes().size() == sizeof(float));

        // And an invalid one leaves it to the material
        properties.SetTexture("A", TextureHandle::Invalid());
        CHECK(properties.Entries().size() == 1);
    }

    SECTION("Resetting the packet empties them")
    {
        frame.AddProperties(MaterialProperties().Set("Tint", 2.0f));
        packet.Reset();

        const MaterialPropertiesId after = frame.AddProperties(MaterialProperties().Set("Tint", 3.0f));
        CHECK(after.Index() == 0);
        CHECK(ReadValue<float>(packet.GetPropertyBytes(after), 0) == 3.0f);
    }
}

TEST_CASE("A mesh drawn with properties puts them on every submesh draw", "[frame]")
{
    GpuMesh mesh;
    mesh.SubMeshes = { { .FirstIndex = 0, .IndexCount = 3, .MaterialSlot = 0 }, { .FirstIndex = 3, .IndexCount = 6, .MaterialSlot = 0 } };

    FramePacket packet;
    FrameRecorder frame(packet);
    PassBuilder pass = frame.AddPass({});

    const MaterialPropertiesId tint = frame.AddProperties(MaterialProperties().Set("Tint", 2.0f));
    pass.DrawMesh(mesh, {}, {}, { .MaterialOverride = kOverride, .Properties = tint });
    pass.DrawMesh(mesh, {}, {}, { .MaterialOverride = kOverride });

    const std::span<const DrawItem> draws = pass.GetDraws();
    REQUIRE(draws.size() == 4);
    CHECK(draws[0].Properties == tint);
    CHECK(draws[1].Properties == tint);
    CHECK_FALSE(draws[2].Properties.IsValid());
    CHECK_FALSE(draws[3].Properties.IsValid());
}

namespace
{
    // What the shared property rules read of the resource managers, as a stand-in
    struct FakeShading
    {
        struct Material
        {
            ShaderHandle Shader;
        };

        ShaderInterface Interface;

        [[nodiscard]] Material GetMaterial(MaterialHandle) const { return { ShaderHandle{ 1, 1 } }; }
        [[nodiscard]] const ShaderInterface& GetShaderInterface(ShaderHandle) const { return Interface; }
    };

    ShaderInterface MakeTintedShader()
    {
        ShaderInterface shader;
        shader.MaterialBlockSize = 16;
        shader.Properties.emplace(PropertyId("Color"), ShaderPropertyInfo{ .Offset = 0, .Size = 12, .Type = ShaderDataType::Float3, .Name = "Color" });
        shader.Properties.emplace(PropertyId("Amount"), ShaderPropertyInfo{ .Offset = 12, .Size = 4, .Type = ShaderDataType::Float, .Name = "Amount" });
        shader.Textures.emplace(PropertyId("Albedo"), ShaderMaterialTexture{ .Binding = 1, .Name = "Albedo" });
        shader.Textures.emplace(PropertyId("Normal"), ShaderMaterialTexture{ .Binding = 2, .Name = "Normal" });
        return shader;
    }
}

TEST_CASE("A draw's material block and textures follow its properties", "[frame]")
{
    const ShaderInterface shader = MakeTintedShader();

    std::array<float, 4> materialValues = { 1.0f, 2.0f, 3.0f, 4.0f };
    const auto materialBytes = std::as_bytes(std::span(materialValues));

    SECTION("The block is the material's with the values written over it")
    {
        const MaterialProperties properties = MaterialProperties().Set("Amount", 9.0f).Set("Missing", 5.0f).Set("Color", glm::vec4(0.0f));

        std::array<float, 4> block{};
        WriteMaterialBlock(std::as_writable_bytes(std::span(block)), materialBytes, shader, properties.Entries(), properties.Bytes());

        // Amount fits and is written. Color is a vec4 for a property of 12 bytes, so it is too big and the material's stays.
        CHECK(block == std::array<float, 4>{ 1.0f, 2.0f, 3.0f, 9.0f });
    }

    SECTION("A texture entry writes nothing to the block")
    {
        const MaterialProperties properties = MaterialProperties().SetTexture("Albedo", TextureHandle{ 5, 1 });

        std::array<float, 4> block{};
        WriteMaterialBlock(std::as_writable_bytes(std::span(block)), materialBytes, shader, properties.Entries(), properties.Bytes());
        CHECK(block == materialValues);
    }

    SECTION("Only properties that write a value need a block of their own")
    {
        CHECK(SetsValues(MaterialProperties().Set("Amount", 1.0f).Entries(), shader));
        CHECK_FALSE(SetsValues(MaterialProperties().SetTexture("Albedo", TextureHandle{ 5, 1 }).Entries(), shader));
        CHECK_FALSE(SetsValues(MaterialProperties().Set("Missing", 1.0f).Entries(), shader));
        CHECK_FALSE(SetsValues(MaterialProperties().Set("Color", glm::vec4(0.0f)).Entries(), shader));

        ShaderInterface noBlock;
        noBlock.Properties.emplace(PropertyId("Amount"), ShaderPropertyInfo{ .Offset = 0, .Size = 4, .Type = ShaderDataType::Float, .Name = "Amount" });
        CHECK_FALSE(SetsValues(MaterialProperties().Set("Amount", 1.0f).Entries(), noBlock));
    }

    SECTION("A texture is the draw's, else the material's, else none")
    {
        const TextureHandle fromMaterial{ 3, 1 };
        const TextureHandle fromDraw{ 4, 1 };

        MaterialTextures textures;
        textures.emplace(PropertyId("Albedo"), fromMaterial);

        const MaterialProperties properties = MaterialProperties().SetTexture("Albedo", fromDraw);

        CHECK(DrawTexture(PropertyId("Albedo"), textures, properties.Entries()) == fromDraw);
        CHECK(DrawTexture(PropertyId("Albedo"), textures, {}) == fromMaterial);
        CHECK_FALSE(DrawTexture(PropertyId("Normal"), textures, properties.Entries()));
    }

    SECTION("A frame's draws with properties are counted")
    {
        FramePacket packet;
        FrameRecorder frame(packet);

        const MaterialPropertiesId values = frame.AddProperties(MaterialProperties().Set("Amount", 1.0f));
        const MaterialPropertiesId texture = frame.AddProperties(MaterialProperties().SetTexture("Albedo", TextureHandle{ 5, 1 }));

        PassBuilder pass = frame.AddPass({});
        pass.Draw(DrawItem{ .Material = kMaterial });
        pass.Draw(DrawItem{ .Material = kMaterial, .Properties = values });
        frame.AddPass({}).Draw(DrawItem{ .Material = kMaterial, .Properties = texture });
        frame.AddPass({}).Draw(DrawItem{ .Material = kMaterial, .Properties = values });

        FakeShading shading;
        shading.Interface = shader;

        const MaterialPropertiesBudget budget = CountMaterialProperties(packet, shading, 64);

        // Three draws have properties, with two texture slots each, and two of them write the block of 16 bytes, up to 64
        CHECK(budget.Draws == 3);
        CHECK(budget.Textures == 6);
        CHECK(budget.BlockBytes == 128);
    }
}

namespace
{
    // A block of 16 floats worth of bytes with a vector, an int, and matrices padded as a GPU block pads them
    ShaderInterface MakeTypedShader()
    {
        ShaderInterface shader;
        shader.MaterialBlockSize = 160;
        shader.Properties.emplace(PropertyId("Color"), ShaderPropertyInfo{ .Offset = 0, .Size = 16, .Type = ShaderDataType::Float4, .Name = "Color" });
        shader.Properties.emplace(PropertyId("Count"), ShaderPropertyInfo{ .Offset = 16, .Size = 4, .Type = ShaderDataType::Int, .Name = "Count" });

        // HLSL float3x4: three rows of four, stored by columns of 16 bytes (a column has three rows)
        shader.Properties.emplace(PropertyId("Columns"), ShaderPropertyInfo{
            .Offset = 32, .Size = 64, .Type = ShaderDataType::Float3x4, .MatrixStride = 16, .RowMajor = false, .Name = "Columns" });

        // The same, stored by rows of 16 bytes, which a row of four fills
        shader.Properties.emplace(PropertyId("Rows"), ShaderPropertyInfo{
            .Offset = 96, .Size = 48, .Type = ShaderDataType::Float3x4, .MatrixStride = 16, .RowMajor = true, .Name = "Rows" });
        return shader;
    }

    float FloatAt(const std::vector<std::byte>& block, std::size_t offset)
    {
        float value = 0.0f;
        std::memcpy(&value, block.data() + offset, sizeof(float));
        return value;
    }
}

TEST_CASE("A value of another type than its property is skipped, even when it fits", "[frame]")
{
    const ShaderInterface shader = MakeTypedShader();

    CHECK(SetsValues(MaterialProperties().Set("Color", glm::vec4(0.0f)).Entries(), shader));
    CHECK_FALSE(SetsValues(MaterialProperties().Set("Color", glm::vec2(0.0f)).Entries(), shader));
    CHECK_FALSE(SetsValues(MaterialProperties().Set("Color", glm::ivec4(0)).Entries(), shader));
    CHECK_FALSE(SetsValues(MaterialProperties().Set("Count", 1.0f).Entries(), shader));
    CHECK(SetsValues(MaterialProperties().Set("Count", int32_t(1)).Entries(), shader));
    CHECK_FALSE(SetsValues(MaterialProperties().Set("Count", uint32_t(1)).Entries(), shader));

    // A glm matrix names its columns first, so a mat4x3 is HLSL's float3x4
    CHECK(SetsValues(MaterialProperties().Set("Columns", glm::mat4x3(1.0f)).Entries(), shader));
    CHECK_FALSE(SetsValues(MaterialProperties().Set("Columns", glm::mat3x4(1.0f)).Entries(), shader));
}

TEST_CASE("A value of another type is warned about once for each property of a shader, by the warnings its caller keeps", "[frame]")
{
    const ShaderInterface shader = MakeTypedShader();
    const ShaderHandle first{ 1, 1 };
    const ShaderHandle second{ 2, 1 };
    const MaterialProperties mistyped = MaterialProperties().Set("Color", glm::vec2(0.0f)).Set("Count", 1.0f).Set("Missing", 1.0f);

    const LogCounter warnings(LogLevel::Warn, "so the value is skipped");
    ShaderPropertyWarnings warned;

    // Checking the entries changes nothing it could share with another caller
    CHECK_FALSE(SetsValues(mistyped.Entries(), shader));
    CHECK(warnings.Count() == 0);

    WarnMistypedValues(mistyped.Entries(), first, shader, warned);
    CHECK(warnings.Count() == 2);

    WarnMistypedValues(mistyped.Entries(), first, shader, warned);
    WarnMistypedValues(MaterialProperties().Set("Color", glm::vec4(0.0f)).Entries(), first, shader, warned);
    CHECK(warnings.Count() == 2);

    WarnMistypedValues(mistyped.Entries(), second, shader, warned);
    CHECK(warnings.Count() == 4);

    ShaderPropertyWarnings other;
    WarnMistypedValues(mistyped.Entries(), first, shader, other);
    CHECK(warnings.Count() == 6);

    warned.Forget(first);
    WarnMistypedValues(mistyped.Entries(), first, shader, warned);
    CHECK(warnings.Count() == 8);
}

TEST_CASE("A matrix is written the way the block stores it, and the padding is left alone", "[frame]")
{
    const ShaderInterface shader = MakeTypedShader();

    // The elements are numbered by row and column, glm's m[column][row]
    glm::mat4x3 matrix(0.0f);
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 3; ++row)
            matrix[column][row] = static_cast<float>(row * 10 + column + 1);
    }

    const MaterialProperties properties = MaterialProperties().Set("Columns", matrix).Set("Rows", matrix);

    std::vector<std::byte> block(shader.MaterialBlockSize, std::byte{ 0xAB });
    const std::vector<std::byte> material(shader.MaterialBlockSize, std::byte{ 0xAB });
    WriteMaterialBlock(block, material, shader, properties.Entries(), properties.Bytes());

    // By columns: column c at 32 + 16c, its three rows one after the other, the fourth float is padding
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 3; ++row)
            CHECK(FloatAt(block, 32 + column * 16 + row * 4) == static_cast<float>(row * 10 + column + 1));
    }

    CHECK(std::to_integer<int>(block[32 + 12]) == 0xAB);

    // By rows: row r at 96 + 16r, its four columns one after the other
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 4; ++column)
            CHECK(FloatAt(block, 96 + row * 16 + column * 4) == static_cast<float>(row * 10 + column + 1));
    }
}

TEST_CASE("Material values are made from the numbers of an asset", "[frame]")
{
    const ShaderInterface shader = MakeTypedShader();
    const auto bytesOf = [&](const char* name, std::vector<float> numbers, std::vector<float> fallback = {})
    {
        return MaterialValueBytes(shader.Properties.at(PropertyId(name)), numbers, fallback);
    };

    SECTION("Missing numbers come from the fallback, then zero, and extra ones are dropped")
    {
        const auto bytes = bytesOf("Color", { 1.0f, 2.0f }, { 9.0f, 9.0f, 3.0f });
        REQUIRE(bytes.size() == 16);
        CHECK(FloatAt(bytes, 0) == 1.0f);
        CHECK(FloatAt(bytes, 4) == 2.0f);
        CHECK(FloatAt(bytes, 8) == 3.0f);
        CHECK(FloatAt(bytes, 12) == 0.0f);

        CHECK(bytesOf("Color", { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f }).size() == 16);
        CHECK(FloatAt(bytesOf("Color", { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f }), 12) == 4.0f);
    }

    SECTION("An int is rounded")
    {
        const auto bytes = bytesOf("Count", { 2.6f });
        int32_t value = 0;
        std::memcpy(&value, bytes.data(), 4);
        CHECK(value == 3);
    }

    SECTION("A matrix is listed row by row and stored column by column")
    {
        std::vector<float> numbers;
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 4; ++column)
                numbers.push_back(static_cast<float>(row * 10 + column + 1));
        }

        const auto bytes = bytesOf("Columns", numbers);
        REQUIRE(bytes.size() == 48);

        // glm's column c, row r is at (c * 3 + r)
        for (int column = 0; column < 4; ++column)
        {
            for (int row = 0; row < 3; ++row)
                CHECK(FloatAt(bytes, (column * 3 + row) * 4) == static_cast<float>(row * 10 + column + 1));
        }
    }
}

TEST_CASE("A material block has the defaults, with the values over them", "[frame]")
{
    ShaderInterface shader = MakeTypedShader();
    shader.Properties.at(PropertyId("Color")).Default = { 1.0f, 0.5f, 0.25f, 1.0f };
    shader.Properties.at(PropertyId("Count")).Default = { 7.0f };

    // Listed row by row: 0 1 2 3 / 10 11 12 13 / 20 21 22 23
    std::vector<float> basis;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 4; ++column)
            basis.push_back(static_cast<float>(row * 10 + column));
    }
    shader.Properties.at(PropertyId("Columns")).Default = basis;

    shader.Textures.emplace(PropertyId("Albedo"), ShaderMaterialTexture{ .Binding = 1, .Name = "Albedo" });

    SECTION("What the values leave out stays at its default")
    {
        const std::vector<std::byte> block = MaterialBlock(shader, MaterialProperties().Set("Color", glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)));

        REQUIRE(block.size() == shader.MaterialBlockSize);
        CHECK(FloatAt(block, 8) == 1.0f);
        CHECK(FloatAt(block, 4) == 0.0f);

        int32_t count = 0;
        std::memcpy(&count, block.data() + 16, sizeof(count));
        CHECK(count == 7);

        // The default matrix's row 1, column 2 is 12, and goes to column 2 of the block, at its row 1
        CHECK(FloatAt(block, 32 + 2 * 16 + 1 * 4) == 12.0f);
    }

    SECTION("A value of another type, or of a name the shader doesn't have, leaves the default")
    {
        const std::vector<std::byte> block = MaterialBlock(shader, MaterialProperties().Set("Color", glm::vec2(0.0f)).Set("Missing", 3.0f));
        CHECK(FloatAt(block, 0) == 1.0f);
        CHECK(FloatAt(block, 4) == 0.5f);
    }

    SECTION("Only the slots of the shader are textures of the material")
    {
        const MaterialTextures textures = MaterialTexturesOf(shader, MaterialProperties()
            .SetTexture("Albedo", TextureHandle{ 5, 1 }).SetTexture("NotASlot", TextureHandle{ 6, 1 }).Set("Color", glm::vec4(0.0f)));

        CHECK(textures.size() == 1);
        CHECK(textures.at(PropertyId("Albedo")) == TextureHandle{ 5, 1 });
    }
}
