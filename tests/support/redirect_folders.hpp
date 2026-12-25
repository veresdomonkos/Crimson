#pragma once
#include <cstdlib>
#include <filesystem>

// For the programs that start a real editor, which must leave the user's own folders alone
namespace crimson::tests
{
    // The editor keeps its layout, settings and recent projects under the folder that is given
    inline void RedirectUserConfig(const std::filesystem::path& folder)
    {
#ifdef _WIN32
        _wputenv_s(L"APPDATA", folder.c_str());
#else
        setenv("XDG_CONFIG_HOME", folder.c_str(), 1);
#endif
    }

    // What the engine's own assets import to is kept in one folder for the whole run, the one CRIMSON_CACHE names, as CI does to
    // keep them between runs. Without it they go in the fallback, and never in the user's real cache.
    inline std::filesystem::path RedirectCache(const std::filesystem::path& fallback)
    {
        if (const char* chosen = std::getenv("CRIMSON_CACHE"); chosen && *chosen)
            return chosen;

#ifdef _WIN32
        _wputenv_s(L"CRIMSON_CACHE", fallback.c_str());
#else
        setenv("CRIMSON_CACHE", fallback.c_str(), 1);
#endif

        return fallback;
    }
}
