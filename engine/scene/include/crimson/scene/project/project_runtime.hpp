#pragma once
#include <filesystem>
#include <functional>
#include <span>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    // What a loaded project runs on: its types, and its assets, which are of those types. The registry outlives
    // the manager, which every user of either goes through.
    class ProjectRuntime
    {
    public:
        // The assets are in assetsRoot, and what importing them makes is kept in cacheFolder (AssetManager). The engine's
        // own assets are in engineResources, which must outlive this. All types are registered by registerTypes, the engine's
        // too, so that they are there when the manager is made. Neither has a default, as what is left out would be missing
        // silently.
        ProjectRuntime(std::span<const EmbeddedFile> engineResources, const std::function<void(TypeRegistry&)>& registerTypes,
                       std::filesystem::path assetsRoot, std::filesystem::path cacheFolder = {});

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
