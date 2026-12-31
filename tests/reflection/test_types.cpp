#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

#include <crimson/assets/asset_builder.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/reflection/type_builder.hpp>

#include "support/log_counter.hpp"
#include "support/script_types.hpp"

using namespace crimson;

namespace
{
    // A kind of asset of the test's own, and what refers to it, which can be registered before it
    struct Note
    {
        std::string Text;

        bool operator==(const Note&) const = default;
    };

    void Describe(AssetBuilder<Note>& note) { note.Named("Note", "Note").File(".note").Export("text", &Note::Text); }

    struct Pinboard
    {
        crimson::TypedAssetID<Note> Pinned;

        bool operator==(const Pinboard&) const = default;
    };

    void Describe(ComponentBuilder<Pinboard>& pinboard) { pinboard.Named("pinboard", "Pinboard").Export("pinned", &Pinboard::Pinned); }

    // Can't be copied, so what it registers can't be edited as a whole
    struct Opaque
    {
        std::unique_ptr<int> Count;
    };

    void Describe(AssetBuilder<Opaque>& opaque) { opaque.Named("opaque", "Opaque"); }

    // No operator==, so it is compared by its fields. Cache isn't one of them.
    struct Rating
    {
        int Stars = 0;
        std::string Label;
        int Cache = 0;
    };

    void Describe(ComponentBuilder<Rating>& rating)
    {
        rating.Named("rating", "Rating").Export("stars", &Rating::Stars).Export("label", &Rating::Label);
    }

    // An operator== that ignores a field the type has, which doesn't count: the fields do
    struct Lenient
    {
        int Seen = 0;
        int Ignored = 0;

        bool operator==(const Lenient& other) const { return Seen == other.Seen; }
    };

    void Describe(ComponentBuilder<Lenient>& lenient)
    {
        lenient.Named("lenient", "Lenient").Export("seen", &Lenient::Seen).Export("ignored", &Lenient::Ignored);
    }

    // Types that take an id another one has
    struct Imposter {};

    void Describe(TypeBuilder<Imposter>& imposter) { imposter.Named("Note", "Imposter"); }
    struct Child {};

    void Describe(TypeBuilder<Child>& child) { child.Named("children", "Child"); }
}

using crimson::tests::LogCounter;

TEST_CASE("Types are listed in the order they were registered, by what they are", "[types]")
{
    TypeRegistry types;
    RegisterEngineTypes(types);

    std::vector<std::string> components;
    for (const TypeInfo& type : Components(types))
        components.push_back(type.Id);

    std::vector<std::string> assets;
    for (const TypeInfo& type : AssetTypes(types))
        assets.push_back(type.Id);

    std::vector<std::string> importers;
    for (const TypeInfo& type : Importers(types))
        importers.push_back(type.Id);

    CHECK(components == std::vector<std::string>{ "entityName", "entityInactive", "transform", "light", "camera", "meshRenderer", "collider", "trigger", "rigidBody" });
    CHECK(assets == std::vector<std::string>{ "Texture", "Mesh", "Shader", "Material", "Scene", "PhysicsMaterial" });
    CHECK(importers == std::vector<std::string>{ "TextureImporter", "ObjImporter", "ShaderImporter", "GltfImporter" });

    // All of them, in the order they were registered
    CHECK(static_cast<size_t>(std::ranges::distance(types.Types())) == components.size() + assets.size() + importers.size());
    CHECK(types.Types().front().Id == "Texture");
}

TEST_CASE("A type has the one role it was described with, and a value has none", "[types]")
{
    const TypeInfo& rating = TypeOf<Rating>();
    CHECK(ComponentOf(rating));
    CHECK_FALSE(AssetOf(rating));
    CHECK_FALSE(ImporterOf(rating));

    const TypeInfo& note = TypeOf<Note>();
    REQUIRE(AssetOf(note));
    CHECK(AssetOf(note)->Extension == ".note");
    CHECK_FALSE(ComponentOf(note));
    CHECK_FALSE(ImporterOf(note));

    const TypeInfo& importer = TypeOf<ObjImporter>();
    REQUIRE(ImporterOf(importer));
    CHECK(ImporterOf(importer)->Main == &TypeOf<Mesh>());
    CHECK_FALSE(ComponentOf(importer));
    CHECK_FALSE(AssetOf(importer));

    // An asset's id is a value, though what it refers to is an asset
    CHECK_FALSE(TypeOf<MeshID>().Role);
    CHECK_FALSE(ComponentOf(TypeOf<float>()));
    CHECK_FALSE(AssetOf(TypeOf<MeshID>()));
}

TEST_CASE("A script component that is made again as a struct has no role left", "[types]")
{
    TypeRegistry types;

    const TypeInfo* script = crimson::tests::RegisterScriptComponent(types, "script", "Script", {});
    REQUIRE(script);
    CHECK(ComponentOf(*script));

    REQUIRE(types.Retire(*script));
    REQUIRE(crimson::tests::RegisterScriptStruct(types, "script", "Script", {}) == script);

    CHECK_FALSE(script->Role);
    CHECK(std::ranges::distance(Components(types)) == 0);
}

TEST_CASE("A type is one TypeInfo for every registry, found by its id", "[types]")
{
    TypeRegistry types;
    RegisterEngineTypes(types);

    TypeRegistry other;
    other.Register<Material>();

    const TypeInfo* material = types.Find("Material");
    REQUIRE(material);

    CHECK(material == &TypeOf<Material>());
    CHECK(other.Find("Material") == material);
    CHECK(types.Find("TextureImporter")->Name == "Texture Importer");
    CHECK(types.Contains(TypeOf<Material>()));

    // Not listed, though it has a TypeInfo as every described type does
    CHECK_FALSE(types.Contains(TypeOf<Note>()));
    CHECK_FALSE(types.Find("Note"));
    CHECK_FALSE(types.Listed(&TypeOf<Note>()));
    CHECK_FALSE(types.Listed(nullptr));
    CHECK(types.Listed(material) == material);
}

TEST_CASE("A type that is listed already, or has an id that is taken, is refused, and so is an id a scene node has", "[types]")
{
    TypeRegistry types;
    REQUIRE(types.Register<Note>());

    SECTION("The same C++ type")
    {
        const LogCounter errors(LogLevel::Error, "is registered already");
        CHECK_FALSE(types.Register<Note>());
        CHECK(errors.Count() == 1);
    }

    SECTION("The same id")
    {
        const LogCounter errors(LogLevel::Error, "already is a type with the id");
        CHECK_FALSE(types.Register<Imposter>());
        CHECK(errors.Count() == 1);
        CHECK(types.Find("Note")->Name == "Note");
    }

    SECTION("An id of a key of a node")
    {
        const LogCounter errors(LogLevel::Error, "can't be a type's id");
        CHECK_FALSE(types.Register<Child>());
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE("A field refers to its asset type by its TypeInfo, so the order of registration doesn't matter", "[types]")
{
    TypeRegistry types;

    // What refers to a type is registered before it
    const TypeInfo* pinboard = types.Register<Pinboard>();
    REQUIRE(pinboard);
    REQUIRE(pinboard->Fields.size() == 1);

    const TypeInfo* note = pinboard->Fields[0].Type->AssetId.Refers;
    REQUIRE(note);
    CHECK(note == &TypeOf<Note>());

    // Not registered yet, so it isn't listed
    CHECK_FALSE(types.Listed(note));

    types.Register<Note>();

    CHECK(types.Listed(note) == note);
    CHECK(types.Find("Note") == note);
}

TEST_CASE("What can be made and copied has the functions for it, and what can't has none", "[types]")
{
    TypeRegistry types;
    RegisterEngineTypes(types);
    types.Register<Opaque>();

    // Material is edited as a whole, a scene can't be copied
    CHECK(TypeOf<Material>().Object.Clone);
    CHECK(TypeOf<TextureImporter>().Object.Clone);
    CHECK_FALSE(TypeOf<SceneAsset>().Object.Clone);
    CHECK_FALSE(TypeOf<Opaque>().Object.Clone);

    // And so is a type that has no operator== of its own
    CHECK(TypeOf<Rating>().Object.Clone);

    SECTION("A value is made, copied and assigned")
    {
        AnyValue made = AnyValue::New(TypeOf<Material>());
        REQUIRE(made.TryAs<Material>());
        Material& material = *made.TryAs<Material>();
        material.Floats["Amount"] = 0.5f;

        AnyValue copy = AnyValue::CopyOf(made.View());
        CHECK(Equal(made.View(), copy.View()));

        copy.TryAs<Material>()->Floats["Amount"] = 0.25f;
        CHECK_FALSE(Equal(made.View(), copy.View()));

        copy.Patch([&](MutAnyPtr target) { TypeOf<Material>().Object.Assign(target, made.View()); });
        CHECK(Equal(made.View(), copy.View()));
    }

    SECTION("A pointer of another type is logged and doesn't take part")
    {
        const LogCounter errors(LogLevel::Error, "is needed");
        const Opaque opaque;
        const Material material;

        CHECK_FALSE(Equal(&material, &opaque));
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE("A type is compared by its described fields", "[types]")
{
    AnyValue first = AnyValue::New(TypeOf<Rating>());
    AnyValue second = AnyValue::CopyOf(first.View());
    CHECK(Equal(first.View(), second.View()));

    SECTION("Any one field that differs makes them different")
    {
        second.TryAs<Rating>()->Stars = 3;
        CHECK_FALSE(Equal(first.View(), second.View()));

        second.TryAs<Rating>()->Stars = 0;
        second.TryAs<Rating>()->Label = "good";
        CHECK_FALSE(Equal(first.View(), second.View()));
    }

    SECTION("What isn't a field doesn't count")
    {
        second.TryAs<Rating>()->Cache = 9;
        CHECK(Equal(first.View(), second.View()));
    }
}

TEST_CASE("A type with an operator== is still compared by its fields, whatever that says", "[types]")
{
    const Lenient first;
    Lenient second{ .Ignored = 5 };

    REQUIRE(first == second);
    CHECK_FALSE(Equal(&first, &second));

    second.Ignored = 0;
    CHECK(Equal(&first, &second));
}

TEST_CASE("A type that is taken back is not found, and is listed again as the same one", "[types]")
{
    TypeRegistry types;
    const TypeInfo* first = types.Register<Note>();
    REQUIRE(first);

    const uint64_t registered = types.Version();

    REQUIRE(types.Retire(TypeOf<Note>()));
    CHECK(types.Version() != registered);
    CHECK_FALSE(types.Contains(TypeOf<Note>()));
    CHECK_FALSE(types.Find("Note"));
    CHECK(std::ranges::empty(AssetTypes(types)));
    CHECK_FALSE(types.Retire(TypeOf<Note>()));

    // What holds its TypeInfo still has one that is valid
    CHECK(first->Id == "Note");

    // Its id isn't free for another type while it is retired
    {
        const LogCounter errors(LogLevel::Error, "already is a type with the id");
        CHECK_FALSE(types.Register<Imposter>());
        CHECK(errors.Count() == 1);
    }

    CHECK(types.Register<Note>() == first);
    CHECK(types.Find("Note") == first);
}

TEST_CASE("A retired id isn't taken by a type of the other kind", "[types]")
{
    TypeRegistry types;

    SECTION("A script type doesn't take a retired C++ type's id")
    {
        REQUIRE(types.Register<Note>());
        REQUIRE(types.Retire(TypeOf<Note>()));

        const LogCounter errors(LogLevel::Error, "already is a type with the id");
        CHECK_FALSE(crimson::tests::RegisterScriptComponent(types, "Note", "Script", {}));
        CHECK(errors.Count() == 1);
        CHECK_FALSE(types.Find("Note"));

        // Its own type still has it back
        CHECK(types.Register<Note>() == &TypeOf<Note>());
    }

    SECTION("A C++ type doesn't take a retired script type's id")
    {
        const TypeInfo* script = crimson::tests::RegisterScriptComponent(types, "Note", "Script", {});
        REQUIRE(script);
        REQUIRE(types.Retire(*script));

        const LogCounter errors(LogLevel::Error, "already is a type with the id");
        CHECK_FALSE(types.Register<Imposter>());
        CHECK(errors.Count() == 1);
        CHECK_FALSE(types.Find("Note"));

        // Its own script type still has it back, as the same TypeInfo
        CHECK(crimson::tests::RegisterScriptComponent(types, "Note", "Script", {}) == script);
    }
}

TEST_CASE("A type retired in one registry is still listed in another", "[types]")
{
    TypeRegistry first;
    TypeRegistry second;
    REQUIRE(first.Register<Note>());
    REQUIRE(second.Register<Note>());

    REQUIRE(first.Retire(TypeOf<Note>()));

    CHECK_FALSE(first.Contains(TypeOf<Note>()));
    CHECK(second.Contains(TypeOf<Note>()));
    CHECK(second.Find("Note") == &TypeOf<Note>());
    CHECK(std::ranges::distance(AssetTypes(second)) == 1);
}
