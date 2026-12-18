#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <tiny_obj_loader.h>

#include "asset_manager/binary_io.hpp"
#include "crimson/asset_manager/assets/material.hpp"
#include "crimson/renderer/shader_compiler.hpp"

namespace crimson
{
    class AssetDatabase;
    class ImportSource;

    // What gives the text of a file, or nothing if it isn't there
    using MtlFileReader = std::function<std::optional<std::string>(const std::filesystem::path&)>;

    // Reads an .obj's .mtl files from its folder through the reader. tinyobj's own reader can't open paths with non-ASCII
    // characters on Windows, and an import wants to know which files were read.
    class MaterialFolderReader final : public tinyobj::MaterialReader
    {
    public:
        MaterialFolderReader(std::filesystem::path folder, MtlFileReader reader) : m_folder(std::move(folder)), m_reader(std::move(reader)) {}

        bool operator()(const std::string& matId, std::vector<tinyobj::material_t>* materials,
                        std::map<std::string, int>* matMap, std::string* warn, std::string* err) override;
    private:
        std::filesystem::path m_folder;
        MtlFileReader m_reader;
    };

    // What the default lit shader starts its properties at, which every material of an import is made against
    struct MtlDefaults
    {
        ShaderID Shader;
        std::unordered_map<std::string, ShaderAnnotation> Annotations;
    };

    [[nodiscard]] MtlDefaults LitDefaults(const AssetDatabase& assets);

    // An .mtl material as one on the default lit shader. Its texture paths are relative to meshFolder, the asset folder of
    // the .obj with a slash at the end, or empty at the top. One that isn't there is logged and left out. The meta of each
    // texture the material names is a dependency of the source's import, as it holds the id the material keeps, and the
    // texture's image isn't, as the material doesn't depend on it.
    [[nodiscard]] Material MaterialFromMtl(const tinyobj::material_t& mtl, const MtlDefaults& lit, std::string_view meshFolder, ImportSource& source);

    // The fields of an .mtl material that MaterialFromMtl reads, as bytes and back, for what an import keeps. Any field read
    // there has to be here, or a cached import makes a different material than a new one. False for bytes that aren't what
    // AppendMtl made.
    void AppendMtl(std::string& bytes, const tinyobj::material_t& mtl);
    [[nodiscard]] bool ReadMtl(Reader& reader, tinyobj::material_t& mtl);
}
