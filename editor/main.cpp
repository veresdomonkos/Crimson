#include "crimson/editor/editor_application.hpp"
#include "crimson/editor/platform.hpp"
#include <crimson/backends/sdl_desktop.hpp>
#include <crimson/core/log.hpp>
#include <crimson/core/profiler.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/renderer/graphics_api.hpp>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

int main(int argc, char* argv[])
{
    const crimson::ProfilerSession profiler;

    crimson::GraphicsApi apiType = crimson::GraphicsApi::Vulkan;
    std::filesystem::path projectPath;

    for (int i = 1; i < argc; ++i)
    {
        std::string_view arg = argv[i];

        if ((arg == "-p" || arg == "--project") && i + 1 < argc)
        {
            projectPath = crimson::editor::platform::CommandLineArgumentPath(++i, argv);
        }
        else if (arg == "-vk" || arg == "--vulkan")
        {
            apiType = crimson::GraphicsApi::Vulkan;
        }
        else if (arg == "-gl" || arg == "--opengl")
        {
            apiType = crimson::GraphicsApi::OpenGL;
        }
        else if (arg == "-h" || arg == "--help")
        {
#ifdef _WIN32
            constexpr const char* program = "CrimsonEditor";
#else
            constexpr const char* program = "crimson-editor";
#endif
            std::cout << "Usage: " << program << " [options]\n"
                      << "Options:\n"
                      << "  -vk, --vulkan    Use Vulkan backend (default, falls back to OpenGL if it can't start)\n"
                      << "  -gl, --opengl    Use OpenGL backend\n"
                      << "  -p,  --project   The project folder to open\n"
                      << "  -h,  --help      Show this help message\n";
            return 0;
        }
    }

    std::vector<crimson::GraphicsApi> apis{ apiType };

    if (apiType == crimson::GraphicsApi::Vulkan)
        apis.push_back(crimson::GraphicsApi::OpenGL);

    crimson::backends::SDLDesktop desktop(apis);

    // Declared after the desktop, which its window needs until it is closed
    std::optional<crimson::editor::EditorApplication> app;

    try
    {
        app.emplace(desktop, crimson::GetEngineResources(), projectPath);
    }
    catch (const std::exception& error)
    {
        if (desktop.Graphics().Api != crimson::GraphicsApi::Vulkan)
            throw;

        // Vulkan started, so it was too late for the desktop to try OpenGL
        LOG_ERROR("[Editor] Can't start with Vulkan: {}. Start the editor with --opengl to use OpenGL instead.", error.what());
        return 1;
    }

    while (app->IsRunning())
    {
        desktop.PollEvents();
        app->RunFrame();
    }

    return 0;
}
