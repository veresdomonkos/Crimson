#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <tuple>

#include <imgui.h>
#include <imgui_internal.h>

#include <crimson/engine_resources/engine_resources.hpp>

#include "imgui_convert.hpp"
#include "imgui_renderer.hpp"
#include "gpu/gpu_test.hpp"

using namespace crimson;
using namespace crimson::editor::ui;
using namespace crimson::tests;

namespace
{
    constexpr uint32_t kSize = 64;

    constexpr glm::ivec3 kBlack(0, 0, 0);
    constexpr glm::ivec3 kRed(255, 0, 0);

    struct ImGuiContextGuard
    {
        ImGuiContextGuard()
        {
            ImGui::CreateContext();
            ImGui::GetIO().IniFilename = nullptr;
        }

        ~ImGuiContextGuard() { ImGui::DestroyContext(); }
        ImGuiContextGuard(const ImGuiContextGuard&) = delete;
        ImGuiContextGuard& operator=(const ImGuiContextGuard&) = delete;
    };
}

TEST_CASE("ImGui draws through the engine, with its own font texture", "[imgui]")
{
    // The renderer goes before the context, as it destroys ImGui's textures
    const ImGuiContextGuard context;
    ImGuiRenderer renderer(*Gpu().GPUResources, GetEngineResources());

    OffscreenTarget target(kSize, kSize);

    ImGui::GetIO().DisplaySize = ImVec2(static_cast<float>(kSize), static_cast<float>(kSize));

    const auto drawFrame = [&]
    {
        ImGui::NewFrame();

        // A red rect near the top left, and some text, which needs the font texture
        ImDrawList* list = ImGui::GetBackgroundDrawList();
        list->AddRectFilled(ImVec2(8.0f, 8.0f), ImVec2(40.0f, 40.0f), IM_COL32(255, 0, 0, 255));
        list->AddText(ImVec2(8.0f, 44.0f), IM_COL32(255, 255, 255, 255), "Crimson");

        ImGui::Render();

        RenderOneFrame([&](FrameRecorder& frame)
        {
            renderer.Record(frame, *ImGui::GetDrawData(), PassInfo{
                .Name = "UI",
                .Colors = { target.Color() },
                .Depth = target.Depth(),
                .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f) }
            });
        });

        return target.Read();
    };

    const Image first = drawFrame();

    // Inside the rect, and outside it: the top of the display is the top of the image
    CHECK(IsNear(first.AtClip(-0.25f, 0.25f), kRed));
    CHECK(IsNear(first.AtClip(0.75f, -0.75f), kBlack));
    CHECK(IsNear(first.AtClip(-0.25f, -0.75f), kBlack));

    // The text is drawn, from the font texture the renderer made
    bool anyText = false;
    for (uint32_t x = 8; x < 56 && !anyText; ++x)
    {
        for (uint32_t row = 4; row < 22; ++row)
            anyText = anyText || first.At(x, row).r > 128;
    }
    CHECK(anyText);

    const ImTextureData* fonts = ImGui::GetIO().Fonts->TexData;
    REQUIRE(fonts);
    CHECK(fonts->Status == ImTextureStatus_OK);
    CHECK(FromImTextureID(fonts->GetTexID()).IsValid());

    // The second frame has nothing to create, and the same buffers to update
    const Image second = drawFrame();
    CHECK(IsNear(second.AtClip(-0.25f, 0.25f), kRed));
    CHECK(IsNear(second.AtClip(0.75f, -0.75f), kBlack));
}

TEST_CASE("ImGui's textures are made, updated and destroyed as it asks, and go with the renderer", "[imgui]")
{
    const ImGuiContextGuard context;

    OffscreenTarget target(kSize, kSize);
    ImGui::GetIO().DisplaySize = ImVec2(static_cast<float>(kSize), static_cast<float>(kSize));

    // A texture of the program's own, which ImGui asks for like it does for its fonts
    constexpr int kSide = 4;
    ImTextureData picture;
    picture.Create(ImTextureFormat_RGBA32, kSide, kSide);
    std::fill_n(static_cast<unsigned char*>(picture.GetPixels()), kSide * kSide * 4, static_cast<unsigned char>(255));
    ImGui::RegisterUserTexture(&picture);

    {
        ImGuiRenderer renderer(*Gpu().GPUResources, GetEngineResources());

        const auto drawFrame = [&](bool showPicture)
        {
            ImGui::NewFrame();

            if (showPicture)
                ImGui::GetBackgroundDrawList()->AddImage(picture.GetTexRef(), ImVec2(0.0f, 0.0f), ImVec2(32.0f, 32.0f));

            ImGui::Render();

            RenderOneFrame([&](FrameRecorder& frame)
            {
                renderer.Record(frame, *ImGui::GetDrawData(), PassInfo{
                    .Name = "UI",
                    .Colors = { target.Color() },
                    .Depth = target.Depth(),
                    .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f) }
                });
            });

            return target.Read();
        };

        // It is made when ImGui wants it, and then it is drawn
        REQUIRE(picture.Status == ImTextureStatus_WantCreate);
        const Image created = drawFrame(true);

        CHECK(picture.Status == ImTextureStatus_OK);
        const ImTextureID id = picture.GetTexID();
        CHECK(FromImTextureID(id).IsValid());
        CHECK(IsNear(created.AtClip(-0.75f, 0.75f), glm::ivec3(255, 255, 255)));

        // The rect that changed is copied, and the frame draws it
        for (int x = 0; x < kSide * kSide; ++x)
        {
            unsigned char* pixel = static_cast<unsigned char*>(picture.GetPixels()) + x * 4;
            pixel[1] = 0;
            pixel[2] = 0;
        }
        picture.UpdateRect = { 0, 0, kSide, kSide };
        picture.Updates.push_back(picture.UpdateRect);
        picture.Status = ImTextureStatus_WantUpdates;

        const Image updated = drawFrame(true);
        CHECK(picture.Status == ImTextureStatus_OK);
        CHECK(picture.GetTexID() == id);
        CHECK(IsNear(updated.AtClip(-0.75f, 0.75f), kRed));

        // ImGui asking for it to go is told it did, and its id means nothing from then on
        picture.WantDestroyNextFrame = true;
        std::ignore = drawFrame(false);

        CHECK(picture.Status == ImTextureStatus_Destroyed);
        CHECK(picture.GetTexID() == ImTextureID_Invalid);
        CHECK_FALSE(FromImTextureID(id).IsValid());
    }

    ImGui::UnregisterUserTexture(&picture);
}

TEST_CASE("The renderer destroys ImGui's textures when it goes, and ImGui is told", "[imgui]")
{
    const ImGuiContextGuard context;

    OffscreenTarget target(kSize, kSize);
    ImGui::GetIO().DisplaySize = ImVec2(static_cast<float>(kSize), static_cast<float>(kSize));

    ImTextureID fontId = ImTextureID_Invalid;

    {
        ImGuiRenderer renderer(*Gpu().GPUResources, GetEngineResources());

        ImGui::NewFrame();
        ImGui::GetBackgroundDrawList()->AddText(ImVec2(8.0f, 8.0f), IM_COL32(255, 255, 255, 255), "Crimson");
        ImGui::Render();

        RenderOneFrame([&](FrameRecorder& frame)
        {
            renderer.Record(frame, *ImGui::GetDrawData(), PassInfo{ .Name = "UI", .Colors = { target.Color() }, .Depth = target.Depth() });
        });

        fontId = ImGui::GetIO().Fonts->TexData->GetTexID();
        REQUIRE(FromImTextureID(fontId).IsValid());
    }

    CHECK_FALSE(FromImTextureID(fontId).IsValid());
    CHECK(ImGui::GetIO().Fonts->TexData->GetTexID() == ImTextureID_Invalid);

    // Destroyed without being asked to, so ImGui wants it made again by whatever renders next
    CHECK(ImGui::GetIO().Fonts->TexData->Status == ImTextureStatus_WantCreate);
}
