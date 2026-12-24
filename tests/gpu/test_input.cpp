#include <catch2/catch_test_macros.hpp>

#include <crimson/core/window.hpp>

#include "gpu/gpu_test.hpp"

using namespace crimson;
using namespace crimson::tests;

// Where the cursor stays isn't checked, as a real one can't be moved from here
TEST_CASE("Locking the cursor of a real window", "[input]")
{
    Window& window = GpuWindow();
    REQUIRE_FALSE(window.IsCursorLocked());

    window.SetCursorLocked(true);
    CHECK(window.IsCursorLocked());

    // For after, as the cursor is hidden now
    window.SetCursorShape(CursorShape::Hand);

    // Locking again, or unlocking twice, changes nothing and logs no error
    window.SetCursorLocked(true);
    CHECK(window.IsCursorLocked());

    window.SetCursorLocked(false);
    CHECK_FALSE(window.IsCursorLocked());

    window.SetCursorLocked(false);
    CHECK_FALSE(window.IsCursorLocked());
}

TEST_CASE("The window gives its OS handle", "[window]")
{
    const OSWindowHandle handle = GpuWindow().GetOSHandle();

#ifdef _WIN32
    CHECK(handle.Kind == WindowSystem::Win32);
#elif defined(__APPLE__)
    CHECK(handle.Kind == WindowSystem::Cocoa);
#else
    CHECK(handle.Kind == WindowSystem::X11);
#endif
    CHECK(handle.Native != 0);
}

TEST_CASE("The window's clipboard keeps text, and every cursor shape can be set", "[window]")
{
    Window& window = GpuWindow();

    // A check mark, in UTF-8
    const std::string text = "Crimson \xE2\x9C\x93";
    window.SetClipboardText(text);
    CHECK(window.GetClipboardText() == text);

    window.SetClipboardText("");
    CHECK(window.GetClipboardText().empty());

    for (const CursorShape shape : { CursorShape::Arrow, CursorShape::TextInput, CursorShape::ResizeAll,
                                     CursorShape::ResizeVertical, CursorShape::ResizeHorizontal,
                                     CursorShape::ResizeDiagonalUp, CursorShape::ResizeDiagonalDown,
                                     CursorShape::Hand, CursorShape::NotAllowed })
    {
        window.SetCursorShape(shape);
    }

    window.SetCursorShape(CursorShape::Arrow);
}

TEST_CASE("A key that prints nothing has a label of our own", "[window]")
{
    CHECK(GpuWindow().GetKeyLabel(KeyPosition::Escape) == "Esc");
    CHECK(GpuWindow().GetKeyLabel(KeyPosition::Space) == "Space");
    CHECK(GpuWindow().GetKeyLabel(KeyPosition::Up) == "Up Arrow");
    CHECK(GpuWindow().GetKeyLabel(KeyPosition::Keypad5) == "Keypad 5");
}
