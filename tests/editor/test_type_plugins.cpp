#include <catch2/catch_test_macros.hpp>

#include <string>

#include <crimson/asset_manager/assets/material.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/asset_manager/assets/shader.hpp>
#include <crimson/asset_manager/assets/texture.hpp>
#include <crimson/types/type_builder.hpp>

#include "crimson_editor/inspector/type_plugin.hpp"

using namespace crimson;
using namespace crimson::editor;

namespace
{
    struct Plain
    {
        int Value = 0;
    };
}

TEST_CASE("The editor has a plugin for each type that needs custom code, and none for the rest", "[type plugins]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);
    types.Register<Plain>("plain", "Plain").Asset();

    const TypePlugins plugins = MakeTypePlugins();

    for (const AssetType type : { AssetType::Of<Material>(), AssetType::Of<Texture>(), AssetType::Of<Mesh>(), AssetType::Of<Shader>(), AssetType::Of<Scene>() })
        CHECK(plugins.For(*types.Find(type)));

    CHECK_FALSE(plugins.For(*types.Find<Plain>()));
    CHECK_FALSE(plugins.For(*types.Find<TextureImporter>()));
    CHECK_FALSE(plugins.For(*types.Find("transform")));
}
