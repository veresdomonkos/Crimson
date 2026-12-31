#include "crimson/scene/project/project_runtime.hpp"

#include <utility>

namespace crimson
{
    static TypeRegistry MakeTypes(const std::function<void(TypeRegistry&)>& registerTypes)
    {
        TypeRegistry types;
        registerTypes(types);
        return types;
    }

    ProjectRuntime::ProjectRuntime(std::span<const EmbeddedFile> engineResources, const std::function<void(TypeRegistry&)>& registerTypes,
                                   std::filesystem::path assetsRoot, std::filesystem::path cacheFolder)
        : m_types(MakeTypes(registerTypes)), m_assets(m_types, engineResources, std::move(assetsRoot), std::move(cacheFolder))
    {
    }
}
