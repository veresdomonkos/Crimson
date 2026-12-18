# Precompiled headers hold only standard and third-party headers, never crimson/ ones, because an edit to a header
# in the list rebuilds the whole target. Files keep their own includes.
# Never add GLFW (only engine/backends/src/glfw/ includes it) or glad, windows.h (only the platform files
# include it) or vk_mem_alloc.h (VMA_IMPLEMENTATION).

# The standard headers most files include
set(CRIMSON_PRECOMPILED_STANDARD
    <algorithm> <array> <cstdint> <filesystem> <functional> <memory> <optional> <span> <string> <string_view>
    <unordered_map> <utility> <vector>
)

# The third-party dependencies that every library includes, for the ones that don't use json or entt
set(CRIMSON_PRECOMPILED_CORE_DEPS
    <fmt/format.h> <fmt/color.h> <glm/glm.hpp>
)

# The third-party dependencies that most of what is above the renderer includes
set(CRIMSON_PRECOMPILED_ENGINE_DEPS
    ${CRIMSON_PRECOMPILED_CORE_DEPS} <nlohmann/json.hpp> <entt/entity/registry.hpp>
)

# CMake adds -Winvalid-pch with a precompiled header on GCC and Clang, so GCC doesn't quietly parse the headers again
# when it rejects a .gch
function(crimson_precompile_headers target)
    target_precompile_headers(${target} PRIVATE ${CRIMSON_PRECOMPILED_STANDARD} ${ARGN})
endfunction()
