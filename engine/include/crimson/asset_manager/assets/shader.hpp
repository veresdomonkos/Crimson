#pragma once
#include <string_view>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/renderer/shader_interface.hpp"

namespace crimson
{
    class ImportOutputs;
    class ImportSource;

    // A shader's source, compiled
    struct Shader
    {
        ShaderBinary Binary;
        ShaderInterface Interface; // what its materials can set
    };

    using ShaderID = TypedAssetID<Shader>;

    // Compiles a shader's source, unless the import cache has it, and reads the includes through the source for a change to
    // one to import it again. There is nothing to choose, so it has no settings.
    struct ShaderImporter
    {
        bool Import(ImportSource& source, ImportOutputs& outputs) const;

        bool operator==(const ShaderImporter&) const = default;
    };

    namespace shaders
    {
        // What a new shader starts as: lit like the default one, with fewer slots, to have something to change
        extern const std::string_view kNewSource;
    }
}
