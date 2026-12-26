#include <algorithm>
#include <exception>
#include <filesystem>
#include <format>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/backends/sdl_desktop.hpp>
#include <crimson/core/log.hpp>
#include <crimson/core/profiler.hpp>

#include "pictures/picture.hpp"
#include "pictures/sample_projects.hpp"
#include "pictures/scenarios.hpp"
#include "pictures/stage.hpp"
#include "support/redirect_folders.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using namespace crimson::pictures;

namespace fs = std::filesystem;

namespace
{
    struct Options
    {
        std::string Backend = "gl";
        fs::path Out;
        fs::path Work;
        std::vector<std::string> Names;
        bool List = false;
        fs::path Docs; // the project the documentation's screenshots show
    };

    constexpr std::string_view kUsage =
        "Usage: crimson_editor_pictures [options] [name...]\n"
        "Writes a picture of the editor for each named scenario, or for all of them.\n"
        "  --docs <project>  The documentation's screenshots instead, of a project with Sponza (docs/development.md)\n"
        "  --backend gl|vk   The graphics backend (gl)\n"
        "  --out <folder>    Where the pictures go (editor_pictures/<backend> in the build folder)\n"
        "  --work <folder>   Where the projects are made, a new or empty folder (a temporary one). The project\n"
        "                    manager shows it.\n"
        "  --list            Only names the scenarios\n";

    std::optional<Options> ReadOptions(int argc, char* argv[])
    {
        Options options;

        for (int i = 1; i < argc; ++i)
        {
            const std::string_view argument = argv[i];
            const bool hasValue = i + 1 < argc;

            if (argument == "--backend" && hasValue)
                options.Backend = argv[++i];
            else if (argument == "--out" && hasValue)
                options.Out = argv[++i];
            else if (argument == "--work" && hasValue)
                options.Work = argv[++i];
            else if (argument == "--list")
                options.List = true;
            else if (argument == "--docs" && hasValue)
                options.Docs = argv[++i];
            else if (argument.starts_with('-'))
                return std::nullopt;
            else
                options.Names.emplace_back(argument);
        }

        if (options.Backend != "gl" && options.Backend != "vk")
            return std::nullopt;

        if (options.Out.empty())
            options.Out = fs::path(CRIMSON_PICTURES_DIR) / options.Backend;

        return options;
    }

    // Whether the picture was written without an error it didn't expect
    bool Make(const Scenario& scenario, backends::SDLDesktop& desktop, const fs::path& folder, const fs::path& out)
    {
        std::vector<std::string> errors;
        const uint64_t subscription = Logger::Subscribe([&](LogLevel level, const std::string& message)
        {
            if (level == LogLevel::Error && (scenario.ExpectedError.empty() || message.find(scenario.ExpectedError) == std::string::npos))
                errors.push_back(message);
        });

        // Subscribing hands over what was logged before, which other scenarios answer for
        errors.clear();

        try
        {
            crimson::pictures::Stage stage(desktop, folder, scenario.Size);
            scenario.Arrange(stage);
            stage.Run(0.5f);

            std::optional<Area> crop;
            if (!scenario.Panel.empty())
                crop = stage.PanelArea(scenario.Panel);

            SavePng(stage.Capture(), out / std::format("{}.png", scenario.Name), crop);
        }
        catch (const std::exception& error)
        {
            errors.emplace_back(error.what());
        }

        Logger::Unsubscribe(subscription);

        for (const std::string& error : errors)
            std::cerr << scenario.Name << ": " << error << "\n";

        return errors.empty();
    }

    bool IsIn(const fs::path& path, const fs::path& folder)
    {
        const fs::path relative = fs::weakly_canonical(fs::absolute(path)).lexically_relative(fs::weakly_canonical(folder));
        return !relative.empty() && *relative.begin() != "..";
    }
}

int main(int argc, char* argv[])
{
    const ProfilerSession profiler;

    const std::optional<Options> options = ReadOptions(argc, argv);
    if (!options)
    {
        std::cerr << kUsage;
        return 1;
    }

    const std::span<const Scenario> scenarios = options->Docs.empty() ? Scenarios() : DocsScenarios();
    if (!options->Docs.empty())
        SetDocsProject(options->Docs);

    if (options->List)
    {
        for (const Scenario& scenario : scenarios)
            std::cout << scenario.Name << "\n";
        return 0;
    }

    // All named ones are looked up first, so a typo costs no time
    std::vector<const Scenario*> chosen;
    for (const Scenario& scenario : scenarios)
    {
        if (options->Names.empty() || std::ranges::contains(options->Names, scenario.Name))
            chosen.push_back(&scenario);
    }

    for (const std::string& name : options->Names)
    {
        if (!std::ranges::contains(scenarios, name, &Scenario::Name))
        {
            std::cerr << name << ": there is no such scenario\n";
            return 1;
        }
    }

    try
    {
        std::optional<tests::TempFolder> temporary;
        const fs::path work = options->Work.empty() ? temporary.emplace().Path() : fs::absolute(options->Work).make_preferred();

        // What is in it is removed between scenarios, so it can't be a folder with something of the user's
        if (fs::exists(work) && !fs::is_empty(work))
        {
            std::cerr << std::format("The work folder {} isn't empty\n", work.string());
            return 1;
        }

        if (IsIn(options->Out, work))
        {
            std::cerr << "The pictures can't go in the work folder, as what is in it is removed\n";
            return 1;
        }

        const bool madeWork = fs::create_directories(work);
        fs::create_directories(options->Out);

        // Each scenario gets the first one anew, and the cache beside it is kept between them
        const fs::path projects = work / "Projects";
        const fs::path cache = work / "cache";
        tests::RedirectUserConfig(projects / "config");
        tests::RedirectCache(cache);

        bool succeeded = true;
        {
            backends::SDLDesktop desktop({ options->Backend == "vk" ? GraphicsApi::Vulkan : GraphicsApi::OpenGL }, backends::WindowMode::Hidden);

            for (const Scenario* scenario : chosen)
            {
                std::cout << scenario->Name << std::endl;
                succeeded = Make(*scenario, desktop, projects, options->Out) && succeeded;
            }
        }

        fs::remove_all(projects);
        fs::remove_all(cache);

        if (madeWork)
            fs::remove(work);

        return succeeded ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
