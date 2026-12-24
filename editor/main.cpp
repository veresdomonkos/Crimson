#include "crimson/editor/editor_application.hpp"
#include "crimson/editor/platform.hpp"
#include <crimson/backends/desktop.hpp>
#include <crimson/core/log.hpp>
#include <crimson/core/profiler.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/renderer/graphics_api.hpp>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string_view>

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
            std::cout << "Usage: CrimsonEditor [options]\n"
                      << "Options:\n"
                      << "  -vk, --vulkan    Use Vulkan backend (default, falls back to OpenGL if it can't start)\n"
                      << "  -gl, --opengl    Use OpenGL backend\n"
                      << "  -p,  --project   The project folder to open\n"
                      << "  -h,  --help      Show this help message\n";
            return 0;
        }
    }

    crimson::backends::Desktop desktop;

    // Declared before the editor, which draws to it until it is destroyed
    crimson::backends::Display display;

    try
    {
        display = desktop.OpenDisplay(apiType, crimson::editor::EditorApplication::StartWindow());
    }
    catch (const std::exception& error)
    {
        if (apiType != crimson::GraphicsApi::Vulkan)
            throw;

        // OpenDisplay left nothing behind, so the OpenGL window is the only one
        LOG_ERROR("[Editor] Vulkan couldn't start ({}), using OpenGL", error.what());
        apiType = crimson::GraphicsApi::OpenGL;
        display = desktop.OpenDisplay(apiType, crimson::editor::EditorApplication::StartWindow());
    }

    crimson::editor::EditorApplication app(*display.Window, *display.Graphics, apiType, crimson::GetEngineResources(), projectPath);

    while (app.IsRunning())
    {
        desktop.PollEvents();
        app.RunFrame();
    }

    return 0;
}
