#pragma once
#include <span>

#include <crimson/core/embedded_resource.hpp>

namespace crimson::tests
{
    // The engine's own files, embedded into the test program by CMake (both CrimsonTests and CrimsonGpuTests have one)
    std::span<const EmbeddedFile> GetEngineResources();
}
