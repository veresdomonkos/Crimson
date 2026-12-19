#pragma once
#include <span>

#include <crimson/core/embedded_resource.hpp>

namespace crimson
{
    // The shaders, materials, meshes and scenes of the engine's libraries, which the programs pass to what reads them
    std::span<const EmbeddedFile> GetEngineResources();
}
