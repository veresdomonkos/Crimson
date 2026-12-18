#pragma once
#include <filesystem>
#include <functional>

#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    // What a loaded project runs on: its types, and its assets, which are of those types. The registry has the engine's own
    // types in it when this is made, and outlives the manager, which every user of either goes through.
    class ProjectRuntime
    {
    public:
        // The assets are in assetsRoot, and what importing them makes is kept in cacheFolder (AssetManager). The engine's
        // own assets are in engineResources, which must outlive this and has no default, as an empty one would silently
        // leave them out. Types the project has besides the engine's are registered by registerTypes, as the manager knows
        // only the ones there are when it is made.
        ProjectRuntime(std::span<const EmbeddedFile> engineResources, std::filesystem::path assetsRoot, std::filesystem::path cacheFolder = {}, const std::function<void(TypeRegistry&)>& registerTypes = {});

        ProjectRuntime(const ProjectRuntime&) = delete;
        ProjectRuntime& operator=(const ProjectRuntime&) = delete;

        [[nodiscard]] TypeRegistry& Types() { return m_types; }
        [[nodiscard]] const TypeRegistry& Types() const { return m_types; }

        [[nodiscard]] AssetManager& Assets() { return m_assets; }
        [[nodiscard]] const AssetManager& Assets() const { return m_assets; }
    private:
        // In the order they are declared, as the manager is made from the types
        TypeRegistry m_types;
        AssetManager m_assets;
    };
}
