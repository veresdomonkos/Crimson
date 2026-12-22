#pragma once
#include <memory>

#include "crimson/editor/inspector/type_plugin.hpp"

namespace crimson::editor
{
    // One for each type that needs custom Inspector code, made by type_plugins.cpp, which is the one place that lists them
    std::unique_ptr<TypePlugin> MakeMaterialPlugin();
    std::unique_ptr<TypePlugin> MakeTexturePlugin();
    std::unique_ptr<TypePlugin> MakeMeshPlugin();
    std::unique_ptr<TypePlugin> MakeShaderPlugin();
    std::unique_ptr<TypePlugin> MakeScenePlugin();
    std::unique_ptr<TypePlugin> MakeMeshRendererPlugin();

    // Opens the asset's file in the program the system has for its type, which is where textures and meshes are edited.
    // Their plugins' Open.
    void OpenOutside(const AssetInfo& asset, EditorContext& editor);
}
