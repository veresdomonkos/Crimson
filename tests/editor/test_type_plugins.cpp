#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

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

    struct Other
    {
        int Value = 0;
    };

    // What a test plugin gives, to tell its addon from another's
    class TaggedAddon final : public InspectorAddon
    {
    public:
        explicit TaggedAddon(int tag) : Tag(tag) {}

        const int Tag;
    };

    // Handles the one type, or none
    class TaggedPlugin final : public TypePlugin
    {
    public:
        TaggedPlugin(int tag, AssetType handled) : m_tag(tag), m_handled(handled) {}

        bool Handles(const TypeRegistration& type) const override { return type.Key == m_handled; }
        std::unique_ptr<InspectorAddon> MakeAddon() const override { return std::make_unique<TaggedAddon>(m_tag); }
    private:
        int m_tag;
        AssetType m_handled;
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

TEST_CASE("The first plugin that handles a type answers for it, and every one that does adds its addon", "[type plugins]")
{
    TypeRegistry types;
    types.Register<Plain>("plain", "Plain").Asset();
    types.Register<Other>("other", "Other").Asset();

    std::vector<std::unique_ptr<TypePlugin>> list;
    list.push_back(std::make_unique<TaggedPlugin>(1, AssetType::Of<Plain>()));
    list.push_back(std::make_unique<TaggedPlugin>(2, AssetType::Of<Plain>()));

    // One that handles nothing there is
    list.push_back(std::make_unique<TaggedPlugin>(3, AssetType::Of<Material>()));

    const TypePlugin* first = list.front().get();
    const TypePlugins plugins(std::move(list));

    const TypeRegistration& plain = *types.Find<Plain>();
    CHECK(plugins.For(plain) == first);

    const std::vector<std::unique_ptr<InspectorAddon>> addons = plugins.MakeAddons(plain);
    REQUIRE(addons.size() == 2);
    CHECK(static_cast<const TaggedAddon&>(*addons[0]).Tag == 1);
    CHECK(static_cast<const TaggedAddon&>(*addons[1]).Tag == 2);

    // A type nothing handles is drawn from its fields, which is no plugin's
    const TypeRegistration& other = *types.Find<Other>();
    CHECK(plugins.For(other) == nullptr);
    CHECK(plugins.MakeAddons(other).empty());
    CHECK_FALSE(plugins.HasOpen(AssetInfo{ .Type = AssetType::Of<Other>() }, types));
    CHECK_FALSE(plugins.DropsInViewport(AssetType::Of<Other>(), types));
}

TEST_CASE("The editor's plugins say which assets can be opened and which are dropped in the Scene view", "[type plugins]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);

    const TypePlugins plugins = MakeTypePlugins();

    CHECK(plugins.DropsInViewport(AssetType::Of<Scene>(), types));
    CHECK_FALSE(plugins.DropsInViewport(AssetType::Of<Material>(), types));

    CHECK(plugins.HasOpen(AssetInfo{ .Type = AssetType::Of<Mesh>() }, types));
    CHECK_FALSE(plugins.HasOpen(AssetInfo{ .Type = AssetType::Of<Material>() }, types));
}
