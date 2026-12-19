#include "crimson/scene/project/project_runtime.hpp"

#include <utility>

#include "crimson/scene/native_types.hpp"

namespace crimson
{
    // The engine's types, then the project's own, which is all of them by the time the manager is made
    static TypeRegistry MakeTypes(const std::function<void(TypeRegistry&)>& registerTypes)
    {
        TypeRegistry types;
        RegisterNativeTypes(types);

        if (registerTypes)
            registerTypes(types);

        return types;
    }

    ProjectRuntime::ProjectRuntime(std::span<const EmbeddedFile> engineResources, std::filesystem::path assetsRoot, std::filesystem::path cacheFolder, const std::function<void(TypeRegistry&)>& registerTypes)
        : m_types(MakeTypes(registerTypes)), m_assets(m_types, engineResources, std::move(assetsRoot), std::move(cacheFolder))
    {
    }
}
