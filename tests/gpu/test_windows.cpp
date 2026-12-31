// What only shown windows have: a swapchain or the default framebuffer, a window manager and the user's clipboard. They run
// with --windows visible.

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL.h>

#include "gpu/gpu_test.hpp"

using namespace crimson;
using namespace crimson::tests;

namespace
{
    // More than are in flight, so that every image and semaphore is used again
    void PresentFrames(const std::initializer_list<const OpenedWindow*> windows, VSync vsync = VSync::Off, int frames = 4)
    {
        for (int i = 0; i < frames; ++i)
        {
            RenderOneFrame([&](FrameRecorder& frame)
            {
                for (const OpenedWindow* window : windows)
                {
                    const TextureHandle backBuffer = frame.Present(window->Surface, window->Window->PixelSize(), vsync);
                    frame.AddPass({ .Colors = { backBuffer }, .Clear = { .Flags = ClearFlags::Color, .Color = glm::vec4(0.2f, 0.4f, 0.6f, 1.0f) } });
                }
            });
        }
    }

    // Skips the test when the windows are hidden
    void RequireShownWindows()
    {
        if (!AreWindowsShown())
            SKIP("Needs --windows visible");
    }
}

TEST_CASE("Nothing of a minimized window is seen, and one that was maximized gets the size it is given", "[visible]")
{
    RequireShownWindows();

    const OpenedWindow opened = OpenTestWindow();
    Window& window = *opened.Window;
    SDL_Window* sdlWindow = SDLWindowOf(window);
    SDL_SyncWindow(sdlWindow);
    TestDesktop().PollEvents();
    CHECK(window.IsVisible());

    SDL_MinimizeWindow(sdlWindow);
    SDL_SyncWindow(sdlWindow);
    if (!(SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_MINIMIZED))
        SKIP("No window manager to minimize the window");

    CHECK_FALSE(window.IsVisible());

    // A frame that presents it anyway leaves it out
    PresentFrames({ &opened });

    window.Restore();
    SDL_SyncWindow(sdlWindow);
    TestDesktop().PollEvents();
    CHECK(window.IsVisible());
    PresentFrames({ &opened });

    window.Maximize();
    SDL_SyncWindow(sdlWindow);
    CHECK(window.Width() > 400);
    PresentFrames({ &opened });

    // As the editor does when a project is closed
    window.Restore();
    window.SetSize(400, 300);
    SDL_SyncWindow(sdlWindow);
    CHECK(window.Width() == 400);
    CHECK(window.Height() == 300);
    PresentFrames({ &opened });
}

TEST_CASE("A shown window is drawn while the one beside it is minimized", "[visible]")
{
    RequireShownWindows();

    const OpenedWindow minimized = OpenTestWindow();
    const OpenedWindow drawn = OpenTestWindow();
    PresentFrames({ &minimized, &drawn });

    SDL_Window* sdlWindow = SDLWindowOf(*minimized.Window);
    SDL_MinimizeWindow(sdlWindow);
    SDL_SyncWindow(sdlWindow);
    TestDesktop().PollEvents();
    if (!(SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_MINIMIZED))
        SKIP("No window manager to minimize the window");

    PresentFrames({ &minimized, &drawn });

    // What a shown window holds can't be read back, so a texture drawn in the same frame says that it was submitted
    const OffscreenTarget target(8, 8);
    RenderOneFrame([&](FrameRecorder& frame)
    {
        for (const OpenedWindow* window : { &minimized, &drawn })
            frame.AddPass({ .Colors = { frame.Present(window->Surface, window->Window->PixelSize(), VSync::Off) }, .Clear = { .Flags = ClearFlags::Color } });

        frame.AddPass({ .Colors = { target.Color() }, .Clear = { .Flags = ClearFlags::Color, .Color = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f) } });
    });
    CHECK(IsNear(target.Read().At(4, 4), { 0, 255, 0 }));

    minimized.Window->Restore();
    SDL_SyncWindow(sdlWindow);
    TestDesktop().PollEvents();
    PresentFrames({ &minimized, &drawn });
}

TEST_CASE("Shown windows are presented together, and one closes while its frames are in flight", "[visible]")
{
    RequireShownWindows();

    const OpenedWindow first = OpenTestWindow();
    {
        const OpenedWindow second = OpenTestWindow();
        PresentFrames({ &first, &second });
    }

    PresentFrames({ &first });

    // And one that was never presented
    { const OpenedWindow unused = OpenTestWindow(); }
    PresentFrames({ &first });
}

TEST_CASE("A shown window is drawn to at every size it is given", "[visible]")
{
    RequireShownWindows();

    const OpenedWindow window = OpenTestWindow();
    TextureHandle first, last;
    RenderOneFrame([&](FrameRecorder& frame) { first = frame.Present(window.Surface, window.Window->PixelSize(), VSync::Off); });

    for (const glm::uvec2 size : { glm::uvec2(400, 300), glm::uvec2(320, 240) })
    {
        window.Window->SetSize(size.x, size.y);
        SDL_SyncWindow(SDLWindowOf(*window.Window));
        PresentFrames({ &window });
    }

    RenderOneFrame([&](FrameRecorder& frame) { last = frame.Present(window.Surface, window.Window->PixelSize(), VSync::Off); });
    CHECK(first == last);
}

TEST_CASE("A shown window's VSync can change from one frame to the next", "[visible]")
{
    RequireShownWindows();

    const OpenedWindow window = OpenTestWindow();

    for (const VSync vsync : { VSync::Off, VSync::On, VSync::Off, VSync::On })
        PresentFrames({ &window }, vsync);
}

TEST_CASE("The back buffer of a shown window can't be read back", "[visible]")
{
    RequireShownWindows();

    const OpenedWindow window = OpenTestWindow();
    TextureHandle backBuffer;
    RenderOneFrame([&](FrameRecorder& frame) { backBuffer = frame.Present(window.Surface, window.Window->PixelSize(), VSync::Off); });

    CHECK(Gpu().GPUResources->ReadColorPixels(backBuffer).empty());
    CHECK(ExpectLoggedErrors("not read back") == 1);
}

TEST_CASE("A window that starts minimized is drawn to once it is restored", "[visible]")
{
    RequireShownWindows();

    // Minimizes the window while it is still being opened, before anything draws to it. SDL restores what was minimized as
    // it was shown, so it has to be done again then.
    const SDL_EventFilter minimize = [](void*, SDL_Event* event)
    {
        if (event->type == SDL_EVENT_WINDOW_SHOWN || event->type == SDL_EVENT_WINDOW_RESTORED)
            SDL_MinimizeWindow(SDL_GetWindowFromID(event->window.windowID));

        return true;
    };

    REQUIRE(SDL_AddEventWatch(minimize, nullptr));
    const OpenedWindow window = OpenTestWindow();
    SDL_RemoveEventWatch(minimize, nullptr);

    SDL_Window* sdlWindow = SDLWindowOf(*window.Window);
    SDL_SyncWindow(sdlWindow);
    if (!(SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_MINIMIZED))
        SKIP("No window manager to minimize the window");

    PresentFrames({ &window });

    window.Window->Restore();
    SDL_SyncWindow(sdlWindow);
    TestDesktop().PollEvents();
    CHECK(window.Window->IsVisible());
    PresentFrames({ &window });
}

// Overwrites what the user copied, so it has a tag of its own to leave out
TEST_CASE("A shown window copies to the desktop's clipboard", "[visible][clipboard]")
{
    RequireShownWindows();

    const OpenedWindow window = OpenTestWindow();

    window.Window->SetClipboardText("Crimson");
    CHECK(window.Window->GetClipboardText() == "Crimson");
    CHECK(SDL_HasClipboardText());
}
