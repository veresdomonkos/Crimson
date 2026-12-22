#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include <crimson/assets/asset_builder.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/native_types.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/shader.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/types/type_builder.hpp>

#include "crimson/editor/inspector/type_plugin.hpp"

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

}

namespace crimson
{
    template <>
    struct TypeDescription<Plain>
    {
        static constexpr std::string_view kId = "test.plain";
        static constexpr std::string_view kName = "Plain";

        static void Describe(TypeBuilder<Plain>& type) { type.Facet<AssetBuilder<Plain>>(); }
    };

    template <>
    struct TypeDescription<Other>
    {
        static constexpr std::string_view kId = "test.other";
        static constexpr std::string_view kName = "Other";

        static void Describe(TypeBuilder<Other>& type) { type.Facet<AssetBuilder<Other>>(); }
    };
}

namespace
{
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
        TaggedPlugin(int tag, const TypeInfo& handled) : m_tag(tag), m_handled(&handled) {}

        bool Handles(const TypeInfo& type) const override { return &type == m_handled; }
        std::unique_ptr<InspectorAddon> MakeAddon() const override { return std::make_unique<TaggedAddon>(m_tag); }
    private:
        int m_tag;
        const TypeInfo* m_handled;
    };
}

TEST_CASE("The editor has a plugin for each type that needs custom code, and none for the rest", "[type plugins]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);
    types.Register<Plain>();

    const TypePlugins plugins = MakeTypePlugins();

    for (const TypeInfo* type : { &TypeOf<Material>(), &TypeOf<Texture>(), &TypeOf<Mesh>(), &TypeOf<Shader>(), &TypeOf<SceneAsset>(), &TypeOf<MeshRendererComponent>() })
        CHECK(plugins.For(*type));

    CHECK_FALSE(plugins.For(TypeOf<Plain>()));
    CHECK_FALSE(plugins.For(TypeOf<TextureImporter>()));
    CHECK_FALSE(plugins.For(*types.Find("transform")));
}

TEST_CASE("A plugin is for the one type it compares with, and not for another that looks like it", "[type plugins]")
{
    const TypePlugins plugins = MakeTypePlugins();

    const TypePlugin* material = plugins.For(TypeOf<Material>());
    REQUIRE(material);

    CHECK(material->Handles(TypeOf<Material>()));
    CHECK_FALSE(material->Handles(TypeOf<Texture>()));
    CHECK_FALSE(material->Handles(TypeOf<SceneAsset>()));

    // Not the plugin of another type either
    CHECK(plugins.For(TypeOf<Texture>()) != material);
    CHECK(plugins.For(TypeOf<Mesh>()) != material);
}

TEST_CASE("The first plugin that handles a type answers for it, and every one that does adds its addon", "[type plugins]")
{
    TypeRegistry types;
    types.Register<Plain>();
    types.Register<Other>();

    std::vector<std::unique_ptr<TypePlugin>> list;
    list.push_back(std::make_unique<TaggedPlugin>(1, TypeOf<Plain>()));
    list.push_back(std::make_unique<TaggedPlugin>(2, TypeOf<Plain>()));

    // One that handles nothing there is
    list.push_back(std::make_unique<TaggedPlugin>(3, TypeOf<Material>()));

    const TypePlugin* first = list.front().get();
    const TypePlugins plugins(std::move(list));

    const TypeInfo& plain = TypeOf<Plain>();
    CHECK(plugins.For(plain) == first);

    const std::vector<std::unique_ptr<InspectorAddon>> addons = plugins.MakeAddons(plain);
    REQUIRE(addons.size() == 2);
    CHECK(static_cast<const TaggedAddon&>(*addons[0]).Tag == 1);
    CHECK(static_cast<const TaggedAddon&>(*addons[1]).Tag == 2);

    // A type nothing handles is drawn from its fields, which is no plugin's
    const TypeInfo& other = TypeOf<Other>();
    CHECK(plugins.For(other) == nullptr);
    CHECK(plugins.MakeAddons(other).empty());
    CHECK_FALSE(plugins.HasOpen(AssetInfo{ .Type = &TypeOf<Other>() }, types));
    CHECK_FALSE(plugins.DropsInViewport(TypeOf<Other>(), types));
}

TEST_CASE("The editor's plugins say which assets can be opened and which are dropped in the Scene view", "[type plugins]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);

    const TypePlugins plugins = MakeTypePlugins();

    CHECK(plugins.DropsInViewport(TypeOf<SceneAsset>(), types));
    CHECK_FALSE(plugins.DropsInViewport(TypeOf<Material>(), types));

    CHECK(plugins.HasOpen(AssetInfo{ .Type = &TypeOf<Mesh>() }, types));
    CHECK_FALSE(plugins.HasOpen(AssetInfo{ .Type = &TypeOf<Material>() }, types));
}
