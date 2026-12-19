#include <string>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>

#include "imgui_platform.hpp"
#include "imgui_textures.hpp"
#include "support/fake_window.hpp"
#include "support/imgui_context.hpp"

using namespace crimson;
using namespace crimson::editor::ui;
using namespace crimson::tests;

namespace
{
    void Send(ImGuiPlatform& platform, Event&& event)
    {
        platform.OnEvent(event);
    }
}

TEST_CASE("ImGui gets its input from the window's events", "[editor][imgui]")
{
    const ImGuiContextGuard context;

    FakeWindow window;
    window.SetSize(640, 480);
    ImGuiPlatform platform(window);

    Send(platform, KeyPressEvent(Key::A, KeyModifiers::Control, false));
    Send(platform, TextInputEvent(U'x'));
    Send(platform, MouseButtonPressEvent(MouseButton::Left, KeyModifiers::Control));
    Send(platform, MouseMoveEvent({ 10.0f, 20.0f }, { 10.0f, 20.0f }));
    Send(platform, MouseScrollEvent({ 0.0f, 2.0f }));
    Send(platform, WindowFocusEvent(true));

    platform.NewFrame(1.0f / 60.0f);
    ImGui::NewFrame();

    const ImGuiIO& io = ImGui::GetIO();

    CHECK(ImGui::IsKeyDown(ImGuiKey_A));
    CHECK(io.KeyCtrl);
    CHECK_FALSE(io.KeyShift);
    REQUIRE(io.InputQueueCharacters.Size == 1);
    CHECK(io.InputQueueCharacters[0] == U'x');
    CHECK(ImGui::IsMouseDown(0));
    CHECK_FALSE(ImGui::IsMouseDown(1));
    CHECK(io.MousePos.x == 10.0f);
    CHECK(io.MousePos.y == 20.0f);
    CHECK(io.MouseWheel == 2.0f);
    CHECK(io.DisplaySize.x == 640.0f);
    CHECK(io.DisplaySize.y == 480.0f);

    ImGui::EndFrame();

    // The release and the mouse leaving
    Send(platform, KeyReleaseEvent(Key::A, KeyModifiers::None));
    Send(platform, MouseButtonReleaseEvent(MouseButton::Left, KeyModifiers::None));
    Send(platform, MouseLeaveEvent());

    platform.NewFrame(1.0f / 60.0f);
    ImGui::NewFrame();

    CHECK_FALSE(ImGui::IsKeyDown(ImGuiKey_A));
    CHECK_FALSE(io.KeyCtrl);
    CHECK_FALSE(ImGui::IsMouseDown(0));
    CHECK_FALSE(ImGui::IsMousePosValid());

    ImGui::EndFrame();
}

TEST_CASE("ImGui gets a key by its letter in the layout, not by its position", "[editor][imgui]")
{
    const ImGuiContextGuard context;

    FakeWindow window;
    ImGuiPlatform platform(window);

    // The key with the Z on a Hungarian keyboard is where a US one has the Y
    Send(platform, KeyPressEvent(Key::Y, Key::Z, KeyModifiers::Control, false));
    platform.NewFrame(1.0f / 60.0f);
    ImGui::NewFrame();

    CHECK(ImGui::IsKeyDown(ImGuiKey_Z));
    CHECK_FALSE(ImGui::IsKeyDown(ImGuiKey_Y));

    ImGui::EndFrame();

    Send(platform, KeyReleaseEvent(Key::Y, Key::Z, KeyModifiers::None));
    platform.NewFrame(1.0f / 60.0f);
    ImGui::NewFrame();

    CHECK_FALSE(ImGui::IsKeyDown(ImGuiKey_Z));

    ImGui::EndFrame();
}

TEST_CASE("ImGui's clipboard and cursor go to the window", "[editor][imgui]")
{
    const ImGuiContextGuard context;

    FakeWindow window;
    ImGuiPlatform platform(window);

    ImGui::SetClipboardText("copied");
    CHECK(window.Clipboard == "copied");

    window.Clipboard = "pasted";
    CHECK(std::string(ImGui::GetClipboardText()) == "pasted");

    platform.NewFrame(1.0f / 60.0f);
    ImGui::NewFrame();
    ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    ImGui::EndFrame();

    CHECK(window.Shape == CursorShape::Arrow);

    platform.NewFrame(1.0f / 60.0f);
    CHECK(window.Shape == CursorShape::TextInput);
}

TEST_CASE("A texture's ImGui id finds its handle, and an id nothing was put in finds none", "[editor][imgui]")
{
    ImGuiTextures textures;
    const TextureHandle first(3, 1);
    const TextureHandle second(4, 2);

    const ImTextureID firstId = textures.Put(first);
    const ImTextureID secondId = textures.Put(second);

    CHECK(firstId != 0);
    CHECK(firstId != secondId);
    CHECK(textures.Get(firstId) == first);
    CHECK(textures.Get(secondId) == second);

    // 0 is ImGui's no texture, which is the invalid handle both ways
    CHECK_FALSE(textures.Get(0).IsValid());
    CHECK(textures.Put(TextureHandle{}) == 0);
    CHECK_FALSE(textures.Get(secondId + 7).IsValid());
}

TEST_CASE("The ids of a frame's images are gone after it, and a managed texture's id stays", "[editor][imgui]")
{
    ImGuiTextures textures;
    const TextureHandle atlas(1, 1);
    const TextureHandle image(2, 1);

    const ImTextureID atlasId = textures.PutManaged(atlas);
    const ImTextureID imageId = textures.Put(image);
    CHECK(textures.Get(imageId) == image);

    textures.EndFrame();

    CHECK_FALSE(textures.Get(imageId).IsValid());
    CHECK(textures.Get(atlasId) == atlas);

    // The slot of an image is used again by the next frame's
    const ImTextureID next = textures.Put(TextureHandle(5, 1));
    CHECK(next == imageId);
    CHECK(textures.Get(atlasId) == atlas);

    textures.Remove(atlasId);
    CHECK_FALSE(textures.Get(atlasId).IsValid());
}
