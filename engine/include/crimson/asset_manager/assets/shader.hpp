#pragma once
#include <array>
#include <optional>
#include <string_view>
#include <vector>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/asset_traits.hpp"
#include "crimson/renderer/shader_interface.hpp"

namespace crimson
{
    // Shaders are imported with nothing to choose, which is what the document having no fields says
    struct ShaderSettings
    {
        bool operator==(const ShaderSettings&) const = default;
    };

    // A shader's source, compiled
    struct Shader
    {
        ShaderBinary Binary;
        ShaderInterface Interface; // what its materials can set
        ShaderSettings Settings;
    };

    using ShaderID = TypedAssetID<Shader>;

    template <>
    struct AssetTraits<Shader>
    {
        static constexpr std::string_view Name = "Shader"; // as files have it
        static constexpr std::array<std::string_view, 1> Extensions = { ".hlsl" };

        using Document = ShaderSettings;
        static constexpr DocumentFile Stored = DocumentFile::Meta;

        static void Fields(FieldBuilder<ShaderSettings>& fields);

        // Compiles it, unless the import cache has it, and reads the includes through the source for a change to one to
        // import it again
        static std::optional<Shader> Import(ShaderSettings document, ImportSource& source);

        static const ShaderSettings& DocumentOf(const Shader& shader) { return shader.Settings; }
        static ShaderSettings& DocumentOf(Shader& shader) { return shader.Settings; }
        static std::vector<CompanionFile> Companions(const Shader&, const AssetInfo&, AssetManager&) { return {}; }
    };

    namespace shaders
    {
        // What a new shader starts as: lit like the default one, with fewer slots, to have something to change
        extern const std::string_view kNewSource;
    }
}
