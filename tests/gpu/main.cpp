#include <catch2/catch_session.hpp>
#include <catch2/internal/catch_clara.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <exception>
#include <filesystem>
#include <iostream>
#include <string>

#include <crimson/core/profiler.hpp>
#include <crimson/assets/import_cache.hpp>

#include "gpu/gpu_test.hpp"
#include "support/redirect_folders.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;

static std::filesystem::path s_userConfig;

namespace
{
    // An editor saves its layout as it closes, and the next test's would open with it, so what is seen would hang on their order
    class FreshUserConfig final : public Catch::EventListenerBase
    {
    public:
        using EventListenerBase::EventListenerBase;

        void testCasePartialStarting(const Catch::TestCaseInfo&, uint64_t) override { std::filesystem::remove_all(s_userConfig); }
    };

    CATCH_REGISTER_LISTENER(FreshUserConfig)
}

int main(int argc, char* argv[])
{
    const ProfilerSession profiler;

    Catch::Session session;

    std::string backend = "gl";
    std::string windows = "hidden";

    session.cli(session.cli() | Catch::Clara::Opt(backend, "gl|vk")["--backend"]("The graphics backend to test")
                              | Catch::Clara::Opt(windows, "hidden|visible")["--windows"]("Whether the windows are shown, which the [visible] tests need"));

    if (const int result = session.applyCommandLine(argc, argv); result != 0)
        return result;

    if (backend != "gl" && backend != "vk")
    {
        std::cerr << "Unknown backend " << backend << "\n";
        return 1;
    }

    if (windows != "hidden" && windows != "visible")
    {
        std::cerr << "Unknown window mode " << windows << "\n";
        return 1;
    }

    tests::SelectBackend(backend == "vk" ? GraphicsApi::Vulkan : GraphicsApi::OpenGL);

    const tests::TempFolder folder;
    s_userConfig = folder.Path() / "config";
    tests::RedirectUserConfig(s_userConfig);

    // The tests that don't start an editor use it too
    ImportCache::Engine().SetFolder(tests::RedirectCache(folder.Path() / "cache"));

    tests::StartCollectingErrors();

    // Without a working backend every test would fail the same way, and fixtures can't clean up after it
    try
    {
        tests::StartDesktop(windows == "visible" ? backends::WindowMode::Visible : backends::WindowMode::Hidden);
    }
    catch (const std::exception& e)
    {
        std::cerr << "Unexpected exception: can't start the " << backend << " backend: " << e.what() << "\n";
        tests::StopCollectingErrors();
        return 1;
    }

    int result = session.run();

    tests::EndDesktop();
    tests::StopCollectingErrors();

    for (const std::string& error : tests::TakeLoggedErrors())
    {
        std::cerr << "Unexpected error: " << error << "\n";
        result = 1;
    }

    return result;
}
