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
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/native_types.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/types/type_builder.hpp>

#include "support/log_counter.hpp"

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
        crimson::TypedAssetID<Note> Pinned;

        bool operator==(const Pinboard&) const = default;
    };

    // Can't be copied, so what it registers has no value hooks
    struct Opaque
    {
        std::unique_ptr<int> Count;
    };

    // No operator==, so it is compared by its fields. Cache isn't one of them.
    struct Rating
    {
        int Stars = 0;
        std::string Label;
        int Cache = 0;
    };

    // An operator== that ignores a field the type has, which is the one that counts
    struct Lenient
    {
        int Seen = 0;
        int Ignored = 0;

        bool operator==(const Lenient& other) const { return Seen == other.Seen; }
    };

    // A value of a field that has no operator== either, and is compared through its own hooks
    struct Badge
    {
        int Level = 0;
    };

    struct Card
    {
        Badge Held;
        int Number = 0;
    };

    // Types that take an id another one has
    struct Imposter {};
    struct Child {};
}

namespace crimson
{
    template <>
    struct TypeDescription<Note>
    {
        static constexpr std::string_view kId = "Note";
        static constexpr std::string_view kName = "Note";

        static void Describe(TypeBuilder<Note>& type)
        {
            type.Facet<AssetBuilder<Note>>(std::vector<std::string>{ ".note" }).Field("text", "Text", &Note::Text);
        }
    };

    template <>
    struct TypeDescription<Pinboard>
    {
        static constexpr std::string_view kId = "pinboard";
        static constexpr std::string_view kName = "Pinboard";

        static void Describe(TypeBuilder<Pinboard>& type)
        {
            type.Facet<ComponentBuilder<Pinboard>>().Field("pinned", "Pinned", &Pinboard::Pinned);
        }
    };

    template <>
    struct TypeDescription<Opaque>
    {
        static constexpr std::string_view kId = "opaque";
        static constexpr std::string_view kName = "Opaque";

        static void Describe(TypeBuilder<Opaque>& type) { type.Facet<AssetBuilder<Opaque>>(); }
    };

    template <>
    struct TypeDescription<Rating>
    {
        static constexpr std::string_view kId = "rating";
        static constexpr std::string_view kName = "Rating";

        static void Describe(TypeBuilder<Rating>& type)
        {
            type.Facet<ComponentBuilder<Rating>>().Field("stars", "Stars", &Rating::Stars).Field("label", "Label", &Rating::Label);
        }
    };

    template <>
    struct TypeDescription<Lenient>
    {
        static constexpr std::string_view kId = "lenient";
        static constexpr std::string_view kName = "Lenient";

        static void Describe(TypeBuilder<Lenient>& type)
        {
            type.Facet<ComponentBuilder<Lenient>>().Field("seen", "Seen", &Lenient::Seen).Field("ignored", "Ignored", &Lenient::Ignored);
        }
    };

    template <>
    struct TypeDescription<Badge>
    {
        static constexpr std::string_view kId = "badge";
        static constexpr std::string_view kName = "Badge";

        static void Describe(TypeBuilder<Badge>& type)
        {
            type.Facet<ComponentBuilder<Badge>>().Field("level", "Level", &Badge::Level);
        }
    };

    // A badge is one value in a card's fields, written as its level
    template <>
    struct FieldTraits<Badge>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, Badge& value, const FieldReadContext&)
        {
            value.Level = j.get<int>();
            return true;
        }

        static std::optional<nlohmann::ordered_json> Write(const Badge& value, ConstAnyPtr) { return value.Level; }

        template <typename T>
        static bool Draw(std::string_view, Badge&, const HintsFor<T, Badge>&, const T&, const Badge&, const FieldWidgets&) { return false; }
    };

    template <>
    struct TypeDescription<Card>
    {
        static constexpr std::string_view kId = "card";
        static constexpr std::string_view kName = "Card";

        static void Describe(TypeBuilder<Card>& type)
        {
            type.Facet<ComponentBuilder<Card>>().Field("held", "Held", &Card::Held).Field("number", "Number", &Card::Number);
        }
    };

    template <>
    struct TypeDescription<Imposter>
    {
        static constexpr std::string_view kId = "Note";
        static constexpr std::string_view kName = "Imposter";
    };

    template <>
    struct TypeDescription<Child>
    {
        static constexpr std::string_view kId = "children";
        static constexpr std::string_view kName = "Child";
    };
}

using namespace crimson;
using crimson::tests::LogCounter;

TEST_CASE("Types are listed in the order they were registered, by what they are", "[types]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);

    std::vector<std::string> components;
    for (const TypeInfo& type : Components(types))
        components.push_back(type.Id);

    std::vector<std::string> assets;
    for (const TypeInfo& type : AssetTypes(types))
        assets.push_back(type.Id);

    std::vector<std::string> importers;
    for (const TypeInfo& type : Importers(types))
        importers.push_back(type.Id);

    CHECK(components == std::vector<std::string>{ "entityName", "entityInactive", "transform", "light", "camera", "meshRenderer" });
    CHECK(assets == std::vector<std::string>{ "Texture", "Mesh", "Shader", "Material", "Scene" });
    CHECK(importers == std::vector<std::string>{ "TextureImporter", "ObjImporter", "ShaderImporter", "GltfImporter" });

    // All of them, in the order they were registered
    CHECK(static_cast<size_t>(std::ranges::distance(types.Types())) == components.size() + assets.size() + importers.size());
    CHECK(types.Types().front().Id == "Texture");
}

TEST_CASE("A type is one TypeInfo for every registry, found by its id", "[types]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);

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

    const AssetDrop* drop = DropOf(pinboard->Fields[0]);
    REQUIRE(drop);
    CHECK(drop->Type == &TypeOf<Note>());

    // Not registered yet, so it isn't listed
    CHECK_FALSE(types.Listed(drop->Type));

    types.Register<Note>();

    CHECK(types.Listed(drop->Type) == drop->Type);
    CHECK(types.Find("Note") == drop->Type);
}

TEST_CASE("What can be made, copied and compared whole has value hooks, and what can't has none", "[types]")
{
    TypeRegistry types;
    RegisterNativeTypes(types);
    types.Register<Opaque>();

    // Material is edited as a whole, a scene can't be copied
    CHECK(TypeOf<Material>().Value);
    CHECK(TypeOf<TextureImporter>().Value);
    CHECK_FALSE(TypeOf<SceneAsset>().Value);
    CHECK_FALSE(TypeOf<Opaque>().Value);

    // And so is a type that has no operator== of its own
    CHECK(TypeOf<Rating>().Value);

    SECTION("The hooks make, copy, compare and assign")
    {
        const ValueHooks& hooks = *TypeOf<Material>().Value;

        AnyValue made = hooks.Construct();
        REQUIRE(made.TryAs<Material>());
        Material& material = *made.TryAs<Material>();
        material.Properties["Color"] = 0.5f;

        AnyValue copy = hooks.Copy(made.View());
        CHECK(hooks.Equal(made.View(), copy.View()));

        copy.TryAs<Material>()->Properties["Color"] = 0.25f;
        CHECK_FALSE(hooks.Equal(made.View(), copy.View()));

        copy.Patch([&](MutAnyPtr target) { hooks.Assign(target, made.View()); });
        CHECK(hooks.Equal(made.View(), copy.View()));
    }

    SECTION("A pointer of another type is logged and doesn't take part")
    {
        const LogCounter errors(LogLevel::Error, "is needed");
        const Opaque opaque;
        const Material material;

        CHECK_FALSE(TypeOf<Material>().Value->Equal(&material, &opaque));
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE("A type without an operator== is compared by its described fields", "[types]")
{
    const ValueHooks& hooks = *TypeOf<Rating>().Value;

    AnyValue first = hooks.Construct();
    AnyValue second = hooks.Copy(first.View());
    CHECK(hooks.Equal(first.View(), second.View()));

    SECTION("Any one field that differs makes them different")
    {
        second.TryAs<Rating>()->Stars = 3;
        CHECK_FALSE(hooks.Equal(first.View(), second.View()));

        second.TryAs<Rating>()->Stars = 0;
        second.TryAs<Rating>()->Label = "good";
        CHECK_FALSE(hooks.Equal(first.View(), second.View()));
    }

    SECTION("What isn't a field doesn't count")
    {
        second.TryAs<Rating>()->Cache = 9;
        CHECK(hooks.Equal(first.View(), second.View()));
    }
}

TEST_CASE("A type with an operator== is compared by it, whatever its fields say", "[types]")
{
    const ValueHooks& hooks = *TypeOf<Lenient>().Value;

    AnyValue first = hooks.Construct();
    AnyValue second = hooks.Copy(first.View());

    second.TryAs<Lenient>()->Ignored = 5;
    CHECK(hooks.Equal(first.View(), second.View()));

    second.TryAs<Lenient>()->Seen = 1;
    CHECK_FALSE(hooks.Equal(first.View(), second.View()));
}

TEST_CASE("A field of a type that has no operator== is compared through that type's hooks", "[types]")
{
    const ValueHooks& hooks = *TypeOf<Card>().Value;

    AnyValue first = hooks.Construct();
    AnyValue second = hooks.Copy(first.View());
    CHECK(hooks.Equal(first.View(), second.View()));

    second.TryAs<Card>()->Held.Level = 2;
    CHECK_FALSE(hooks.Equal(first.View(), second.View()));

    second.TryAs<Card>()->Held.Level = 0;
    second.TryAs<Card>()->Number = 1;
    CHECK_FALSE(hooks.Equal(first.View(), second.View()));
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
        CHECK_FALSE(RegisterRuntimeComponent(types, "Note", "Script").Type());
        CHECK(errors.Count() == 1);
        CHECK_FALSE(types.Find("Note"));

        // Its own type still has it back
        CHECK(types.Register<Note>() == &TypeOf<Note>());
    }

    SECTION("A C++ type doesn't take a retired script type's id")
    {
        const TypeInfo* script = RegisterRuntimeComponent(types, "Note", "Script").Type();
        REQUIRE(script);
        REQUIRE(types.Retire(*script));

        const LogCounter errors(LogLevel::Error, "already is a type with the id");
        CHECK_FALSE(types.Register<Imposter>());
        CHECK(errors.Count() == 1);
        CHECK_FALSE(types.Find("Note"));

        // Its own script type still has it back, as the same TypeInfo
        CHECK(RegisterRuntimeComponent(types, "Note", "Script").Type() == script);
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
