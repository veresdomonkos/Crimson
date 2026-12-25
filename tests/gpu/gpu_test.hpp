#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/backends/sdl_desktop.hpp>
#include <crimson/scene/native_types.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/core/window.hpp>
#include <crimson/assets/gpu/gpu_assets.hpp>
#include <crimson/renderer/graphics_backend.hpp>
#include <crimson/renderer/frame_recorder.hpp>

struct SDL_Window;

namespace crimson::tests
{
    // The backend this run tests, chosen on the command line
    [[nodiscard]] GraphicsApi SelectedBackend();
    void SelectBackend(GraphicsApi type);

    // The one desktop of the run, with the graphics of the backend that was chosen. Its windows are hidden unless the run asked
    // for shown ones.
    void StartDesktop(backends::WindowMode mode);
    void EndDesktop();
    [[nodiscard]] backends::SDLDesktop& TestDesktop();
    [[nodiscard]] bool AreWindowsShown();

    [[nodiscard]] GraphicsBackend& Gpu();

    // A window of 320x240 for what needs one, which closes when it goes
    [[nodiscard]] OpenedWindow OpenTestWindow();

    // SDL's window of a test window
    [[nodiscard]] SDL_Window* SDLWindowOf(Window& window);

    // Every run fails if something logged an error that no test expected, which includes validation errors
    void StartCollectingErrors();
    void StopCollectingErrors();
    [[nodiscard]] std::vector<std::string> TakeLoggedErrors();

    // For a test that expects errors: removes the ones containing the text, and returns how many there were
    int ExpectLoggedErrors(std::string_view text);

    struct Image
    {
        uint32_t Width = 0;
        uint32_t Height = 0;
        std::vector<std::byte> Pixels;

        // Row 0 is at the bottom of clip space
        [[nodiscard]] glm::ivec4 At(uint32_t x, uint32_t row) const;

        // Where a point in clip space lands
        [[nodiscard]] glm::ivec4 AtClip(float x, float y) const;
    };

    [[nodiscard]] bool IsNear(const glm::ivec4& color, const glm::ivec3& expected, int tolerance = 3);

    // The average of a pixel's channels as linear light, for comparing how much light there is
    // in an sRGB encoded image, where twice the value isn't twice the light
    [[nodiscard]] float LinearBrightness(const glm::ivec4& color);

    struct Rgb
    {
        unsigned char R = 0, G = 0, B = 0;
    };

    // An uncompressed BMP. The pixels go from the top row down, the file stores them the other way around.
    [[nodiscard]] std::string MakeBmp(uint32_t width, uint32_t height, const std::vector<Rgb>& pixels);

    // A project's assets, and their GPU copies on the backend, which a test draws with. What it gives is synced first, as a
    // frame would, so it is the assets as they are now.
    // The engine's own types, made before the manager that is made from them
    struct NativeTypes
    {
        NativeTypes() { RegisterNativeTypes(Types); }

        TypeRegistry Types;
    };

    class ProjectAssets : private NativeTypes, public AssetManager
    {
    public:
        explicit ProjectAssets(const std::filesystem::path& root);
        ProjectAssets(GpuResourceManager& gpu, const std::filesystem::path& root);

        // Null, or invalid, for what isn't there
        [[nodiscard]] const GpuMesh* GetMesh(std::string_view path);
        [[nodiscard]] MaterialHandle GetMaterial(std::string_view path);
        [[nodiscard]] ShaderHandle GetShader(std::string_view path);
        [[nodiscard]] TextureHandle GetTexture(std::string_view path);

        GpuAssets Resources;
    };

    // What the back buffer of a window that is never shown holds, which has the given size
    [[nodiscard]] Image ReadBackBuffer(TextureHandle backBuffer, glm::uvec2 size);

    // A color and depth target to render into and read back
    class OffscreenTarget
    {
    public:
        OffscreenTarget(uint32_t width, uint32_t height);
        ~OffscreenTarget();

        OffscreenTarget(const OffscreenTarget&) = delete;
        OffscreenTarget& operator=(const OffscreenTarget&) = delete;

        [[nodiscard]] TextureHandle Color() const { return m_color; }
        [[nodiscard]] TextureHandle Depth() const { return m_depth; }
        [[nodiscard]] Image Read() const;
    private:
        TextureHandle m_color;
        TextureHandle m_depth;
        uint32_t m_width;
        uint32_t m_height;
    };

    // Runs one whole frame, with whatever record adds to it
    void RenderOneFrame(const std::function<void(FrameRecorder&)>& record, const FrameLighting& lighting = {});
}
