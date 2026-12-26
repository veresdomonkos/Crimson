#include "gpu/gpu_test.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>

#include <SDL3/SDL.h>

#include <crimson/core/log.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/asset_loading.hpp"

namespace crimson::tests
{
    constexpr const char* kTestTitle = "Crimson GPU tests";

    static GraphicsApi s_backend = GraphicsApi::OpenGL;

    static std::optional<backends::SDLDesktop> s_desktop;
    static backends::WindowMode s_windowMode = backends::WindowMode::Hidden;

    static uint64_t s_errorSubscription = 0;
    static std::vector<std::string> s_errors;

    GraphicsApi SelectedBackend() { return s_backend; }
    void SelectBackend(GraphicsApi type) { s_backend = type; }

    void StartDesktop(backends::WindowMode mode)
    {
        s_windowMode = mode;
        s_desktop.emplace(std::vector{ s_backend }, mode);
    }

    void EndDesktop() { s_desktop.reset(); }
    backends::SDLDesktop& TestDesktop() { return *s_desktop; }
    bool AreWindowsShown() { return s_windowMode == backends::WindowMode::Visible; }

    GraphicsBackend& Gpu() { return s_desktop->Graphics(); }

    OpenedWindow OpenTestWindow()
    {
        OpenedWindow opened = s_desktop->OpenWindow({ kTestTitle, 320, 240 });
        opened.Window->Show(); // does nothing to the hidden ones
        return opened;
    }

    // The title is the only thing both sides know
    SDL_Window* SDLWindowOf(Window& window)
    {
        window.SetTitle("Looked for");

        int count = 0;
        const std::unique_ptr<SDL_Window*, decltype(&SDL_free)> windows(SDL_GetWindows(&count), SDL_free);
        for (int index = 0; index < count; ++index)
        {
            if (std::string_view(SDL_GetWindowTitle(windows.get()[index])) == "Looked for")
            {
                window.SetTitle(kTestTitle);
                return windows.get()[index];
            }
        }

        FAIL("SDL has no such window");
        return nullptr;
    }

    void StartCollectingErrors()
    {
        s_errorSubscription = Logger::Subscribe([](LogLevel level, const std::string& message)
        {
            if (level == LogLevel::Error)
                s_errors.push_back(message);
        });
    }

    void StopCollectingErrors()
    {
        Logger::Unsubscribe(s_errorSubscription);
    }

    std::vector<std::string> TakeLoggedErrors()
    {
        return std::exchange(s_errors, {});
    }

    int ExpectLoggedErrors(std::string_view text)
    {
        return static_cast<int>(std::erase_if(s_errors, [text](const std::string& error) { return error.find(text) != std::string::npos; }));
    }

    glm::ivec4 Image::At(uint32_t x, uint32_t row) const
    {
        const size_t index = (static_cast<size_t>(row) * Width + x) * 4;

        return {
            std::to_integer<int>(Pixels[index]),
            std::to_integer<int>(Pixels[index + 1]),
            std::to_integer<int>(Pixels[index + 2]),
            std::to_integer<int>(Pixels[index + 3])
        };
    }

    glm::ivec4 Image::AtClip(float x, float y) const
    {
        const auto toPixel = [](float value, uint32_t size)
        {
            return std::clamp(static_cast<int>((value * 0.5f + 0.5f) * static_cast<float>(size)), 0, static_cast<int>(size) - 1);
        };

        return At(static_cast<uint32_t>(toPixel(x, Width)), static_cast<uint32_t>(toPixel(y, Height)));
    }

    bool IsNear(const glm::ivec4& color, const glm::ivec3& expected, int tolerance)
    {
        return std::abs(color.r - expected.r) <= tolerance
            && std::abs(color.g - expected.g) <= tolerance
            && std::abs(color.b - expected.b) <= tolerance;
    }

    float LinearBrightness(const glm::ivec4& color)
    {
        const auto decode = [](int channel)
        {
            const float encoded = static_cast<float>(channel) / 255.0f;
            return encoded <= 0.04045f ? encoded / 12.92f : std::pow((encoded + 0.055f) / 1.055f, 2.4f);
        };

        return (decode(color.r) + decode(color.g) + decode(color.b)) / 3.0f;
    }

    std::string MakeBmp(uint32_t width, uint32_t height, const std::vector<Rgb>& pixels)
    {
        const auto append = [](std::string& out, uint32_t value, int bytes)
        {
            for (int i = 0; i < bytes; ++i)
                out.push_back(static_cast<char>((value >> (i * 8)) & 0xFF));
        };

        const uint32_t rowSize = (width * 3 + 3) / 4 * 4;

        std::string out = "BM";
        append(out, 54 + rowSize * height, 4);
        append(out, 0, 4);
        append(out, 54, 4);
        append(out, 40, 4);
        append(out, width, 4);
        append(out, height, 4);
        append(out, 1, 2);
        append(out, 24, 2);
        append(out, 0, 4);
        append(out, rowSize * height, 4);
        append(out, 0, 16);

        for (uint32_t row = height; row-- > 0;)
        {
            for (uint32_t x = 0; x < width; ++x)
            {
                const Rgb& pixel = pixels[row * width + x];
                out.push_back(static_cast<char>(pixel.B));
                out.push_back(static_cast<char>(pixel.G));
                out.push_back(static_cast<char>(pixel.R));
            }

            out.append(rowSize - width * 3, '\0');
        }

        return out;
    }

    Image ReadBackBuffer(TextureHandle backBuffer, glm::uvec2 size)
    {
        return { size.x, size.y, Gpu().GPUResources->ReadColorPixels(backBuffer) };
    }

    OffscreenTarget::OffscreenTarget(uint32_t width, uint32_t height)
        : m_width(width), m_height(height)
    {
        GpuResourceManager& gpu = *Gpu().GPUResources;
        m_color = gpu.CreateTexture({ .Width = width, .Height = height, .Format = TextureFormat::RGBA8, .Usage = TextureUsage::ColorAttachment | TextureUsage::Sampled }, nullptr);
        m_depth = gpu.CreateTexture({ .Width = width, .Height = height, .Format = TextureFormat::Depth32F, .Usage = TextureUsage::DepthStencilAttachment }, nullptr);
    }

    OffscreenTarget::~OffscreenTarget()
    {
        Gpu().Device->WaitIdle();
        Gpu().GPUResources->DestroyTexture(m_color);
        Gpu().GPUResources->DestroyTexture(m_depth);
    }

    Image OffscreenTarget::Read() const
    {
        return { m_width, m_height, Gpu().GPUResources->ReadColorPixels(m_color) };
    }

    void RenderOneFrame(const std::function<void(FrameRecorder&)>& record, const FrameLighting& lighting)
    {
        TestDesktop().PollEvents();

        Renderer& renderer = *Gpu().Renderer;
        FrameRecorder frame = renderer.BeginRecording();
        frame.Lighting() = lighting;
        record(frame);
        renderer.Submit(std::move(frame));
    }

    ProjectAssets::ProjectAssets(const std::filesystem::path& root)
        : ProjectAssets(*Gpu().GPUResources, root)
    {
    }

    ProjectAssets::ProjectAssets(GpuResourceManager& gpu, const std::filesystem::path& root)
        : AssetManager(NativeTypes::Types, GetEngineResources(), root), Resources(*this, gpu)
    {
        // What a test draws is loaded, as nothing in drawing does
        LoadAll(*this);
        Resources.Sync();
    }

    const GpuMesh* ProjectAssets::GetMesh(std::string_view path)
    {
        Resources.Sync();

        const MeshID id = Database().Find<Mesh>(path);
        Load(id);
        return id && Find(id) ? &Resources.Get(id) : nullptr;
    }

    MaterialHandle ProjectAssets::GetMaterial(std::string_view path)
    {
        Resources.Sync();

        const MaterialID id = Database().Find<Material>(path);
        Load(id);
        return id && Find(id) ? Resources.Get(id) : MaterialHandle::Invalid();
    }

    ShaderHandle ProjectAssets::GetShader(std::string_view path)
    {
        Resources.Sync();
        return Resources.Get(Database().Find<Shader>(path));
    }

    TextureHandle ProjectAssets::GetTexture(std::string_view path)
    {
        Resources.Sync();
        return Resources.Get(Database().Find<Texture>(path));
    }
}
