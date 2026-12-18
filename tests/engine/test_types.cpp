#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include <crimson/asset_manager/assets/material.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/asset_manager/assets/texture.hpp>
#include <crimson/types/type_builder.hpp>

#include "support/log_counter.hpp"

using namespace crimson;
using crimson::tests::LogCounter;

namespace
{
    // A kind of asset of the test's own, and what refers to it, which can be registered before it
    struct Note
    {
        std::string Text;

        bool operator==(const Note&) const = default;
    };

    struct Pinboard
    {
        TypedAssetID<Note> Pinned;

        bool operator==(const Pinboard&) const = default;
    };

    // Not comparable, so what it registers has no value hooks
    struct Opaque
    {
        int Value = 0;
    };

}

TEST_CASE("Types are listed in the order they were registered, by what they are", "[types]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);

    std::vector<std::string> components;
    for (const TypeRegistration& type : types.Components())
        components.push_back(type.Id);

    std::vector<std::string> assets;
    for (const TypeRegistration& type : types.AssetTypes())
        assets.push_back(type.Id);

    std::vector<std::string> importers;
    for (const TypeRegistration& type : types.Importers())
        importers.push_back(type.Id);

    CHECK(components == std::vector<std::string>{ "transform", "light", "camera", "meshRenderer" });
    CHECK(assets == std::vector<std::string>{ "Texture", "Mesh", "Shader", "Material", "Scene" });
    CHECK(importers == std::vector<std::string>{ "TextureImporter", "MeshImporter", "ShaderImporter", "GltfImporter" });

    // All of them, in the order, with the components after the assets
    REQUIRE(types.Types().size() == components.size() + assets.size() + importers.size());
    CHECK(types.Types().front().Id == "Texture");
}

TEST_CASE("A type is found by its key, its id and its C++ type, and named by the registry", "[types]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);

    const TypeRegistration* material = types.Find<Material>();
    REQUIRE(material);

    CHECK(types.Find(AssetType::Of<Material>()) == material);
    CHECK(types.Find("Material") == material);
    CHECK(material->Key == AssetType::Of<Material>());
    CHECK(types.NameOf(AssetType::Of<Material>()) == "Material");
    CHECK(types.Find<TextureImporter>()->Name == "Texture Importer");

    CHECK(types.NameOf(AssetType::Of<Note>()) == "Unknown");
    CHECK_FALSE(types.Find<Note>());
    CHECK_FALSE(types.Find("Note"));
    CHECK(types.NameOf(AssetType{}) == "Unknown");
}

TEST_CASE("A key or an id that is taken is refused, and so is an id a scene node has", "[types]")
{
    TypeRegistry types;
    types.Register<Note>("Note", "Note").Asset({ ".note" });

    SECTION("The same C++ type")
    {
        const LogCounter errors(LogLevel::Error, "is registered already");
        types.Register<Note>("Another", "Another");
        CHECK(errors.Count() == 1);
        CHECK_FALSE(types.Find("Another"));
    }

    SECTION("The same id")
    {
        const LogCounter errors(LogLevel::Error, "already is a type with the id");
        types.Register<Pinboard>("Note", "Pinboard");
        CHECK(errors.Count() == 1);
        CHECK_FALSE(types.Find<Pinboard>());
        CHECK(types.Find("Note")->Name == "Note");
    }

    SECTION("An id of a key of a node")
    {
        const LogCounter errors(LogLevel::Error, "can't be a type's id");
        types.Register<Pinboard>("children", "Pinboard");
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE("A field refers to its asset type by a key, so the order of registration doesn't matter", "[types]")
{
    TypeRegistry types;

    // What refers to a type is registered before it
    types.Register<Pinboard>("pinboard", "Pinboard").Component().Field("pinned", "Pinned", &Pinboard::Pinned);

    const TypeRegistration* pinboard = types.Find<Pinboard>();
    REQUIRE(pinboard);
    REQUIRE(pinboard->Fields.size() == 1);
    REQUIRE(pinboard->Fields[0].Drop);
    CHECK(pinboard->Fields[0].Drop->Type == AssetType::Of<Note>());

    // Not registered yet, so it has no name to give
    CHECK(types.NameOf(pinboard->Fields[0].Drop->Type) == "Unknown");

    types.Register<Note>("Note", "Note").Asset({ ".note" }).Field("text", "Text", &Note::Text);

    CHECK(types.NameOf(pinboard->Fields[0].Drop->Type) == "Note");
    CHECK(types.Find(pinboard->Fields[0].Drop->Type)->Id == "Note");
}

TEST_CASE("What can be made, copied and compared whole has value hooks, and what can't has none", "[types]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);

    // Material is edited as a whole, a scene can't be copied
    CHECK(types.Find<Material>()->Value);
    CHECK(types.Find<TextureImporter>()->Value);
    CHECK_FALSE(types.Find<Scene>()->Value);

    types.Register<Opaque>("opaque", "Opaque").Asset();
    CHECK_FALSE(types.Find<Opaque>()->Value);

    SECTION("The hooks make, copy, compare and assign")
    {
        const ValueHooks& hooks = *types.Find<Material>()->Value;

        entt::any made = hooks.Construct();
        Material& material = *static_cast<Material*>(made.data());
        material.Properties["Color"] = 0.5f;

        entt::any copy = hooks.Copy(&material);
        CHECK(hooks.Equal(&material, copy.data()));

        static_cast<Material*>(copy.data())->Properties["Color"] = 0.25f;
        CHECK_FALSE(hooks.Equal(&material, copy.data()));

        hooks.Assign(&material, copy.data());
        CHECK(hooks.Equal(&material, copy.data()));
    }
}

TEST_CASE("A type that is taken back is not found, and can be registered again", "[types]")
{
    TypeRegistry types;
    types.Register<Note>("Note", "Note").Asset({ ".note" });

    const uint64_t registered = types.Version();
    const TypeRegistration* first = types.Find<Note>();
    REQUIRE(first);

    REQUIRE(types.Unregister(AssetType::Of<Note>()));
    CHECK(types.Version() != registered);
    CHECK_FALSE(types.Find<Note>());
    CHECK_FALSE(types.Find("Note"));
    CHECK(types.AssetTypes().empty());
    CHECK_FALSE(types.Unregister(AssetType::Of<Note>()));

    types.Register<Note>("Note", "Note").Asset({ ".note" });
    REQUIRE(types.Find<Note>());
    CHECK(types.Find<Note>() != first);
}
