#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/assets/asset_fields.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/renderer/light.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/entity_fields.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/types/type_builder.hpp>

#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
    // One member of every value type a field can be
    struct Sample
    {
        bool Flag = false;
        int32_t Count = 0;
        float Amount = 0.0f;
        glm::vec3 Offset{ 0.0f };
        std::string Title;
        Color Tint{ glm::vec3(0.0f) };
        LightType Kind = LightType::Point;
        TextureID Image;
        std::vector<MaterialID> Materials;
        std::map<std::string, TextureID> Textures;
        std::map<std::string, MaterialPropertyValue> Values;
        EntityID Owner;
    };

    struct Links
    {
        EntityID Target;
        std::vector<EntityID> Targets;
        std::map<std::string, EntityID> Named;
    };

    struct LinksWrapper
    {
        Links Inner;
    };

    struct Wrapper
    {
        Sample Inner;
        float Loose = 0.0f;
    };

    struct Remapping
    {
        SubAssetRemap<Material> Remap;
        std::map<std::string, MaterialID> Plain;
    };

    // Nothing that a field can be of is described by it, so it can be told from the types that are
    struct Stranger {};

    // Has JSON, and no operator== to tell a change by
    struct Uncompared
    {
        int32_t Level = 0;
    };
}

namespace crimson
{
    template <>
    struct TypeDescription<Sample>
    {
        static constexpr std::string_view kId = "test.sample";
        static constexpr std::string_view kName = "Sample";

        static void Describe(TypeBuilder<Sample>& type)
        {
            type.Field("flag", "Flag", &Sample::Flag)
                .Field("count", "Count", &Sample::Count, { .Range = std::pair(0.0f, 9.0f), .Speed = 1.0f })
                .Field("amount", "Amount", &Sample::Amount)
                .Field("offset", "Offset", &Sample::Offset, { .Uniform = true })
                .Field("title", "Title", &Sample::Title)
                .Field("tint", "Tint", &Sample::Tint)
                .Field("kind", "Kind", &Sample::Kind)
                .Field("image", "Image", &Sample::Image)
                .Field("materials", "Materials", &Sample::Materials)
                .Field("textures", "Textures", &Sample::Textures)
                .Field("values", "Values", &Sample::Values)
                .Field("owner", "Owner", &Sample::Owner);
        }
    };

    template <>
    struct TypeDescription<Links>
    {
        static constexpr std::string_view kId = "test.links";
        static constexpr std::string_view kName = "Links";
    };

    template <>
    struct TypeDescription<LinksWrapper>
    {
        static constexpr std::string_view kId = "test.links_wrapper";
        static constexpr std::string_view kName = "Links wrapper";

        static void Describe(TypeBuilder<LinksWrapper>& type)
        {
            type.Field("target", "Target", [](const LinksWrapper& wrapper) -> const auto& { return wrapper.Inner.Target; })
                .Field("targets", "Targets", [](const LinksWrapper& wrapper) -> const auto& { return wrapper.Inner.Targets; })
                .Field("named", "Named", [](const LinksWrapper& wrapper) -> const auto& { return wrapper.Inner.Named; });
        }
    };

    template <>
    struct TypeDescription<Wrapper>
    {
        static constexpr std::string_view kId = "test.wrapper";
        static constexpr std::string_view kName = "Wrapper";

        static void Describe(TypeBuilder<Wrapper>& type)
        {
            type.Field("settings.image", "Image", [](const Wrapper& wrapper) -> const auto& { return wrapper.Inner.Image; })
                .Field("settings.count", "Count", [](const Wrapper& wrapper) -> const auto& { return wrapper.Inner.Count; })
                .Field("loose", "Loose", &Wrapper::Loose);
        }
    };

    template <>
    struct TypeDescription<Remapping>
    {
        static constexpr std::string_view kId = "test.remapping";
        static constexpr std::string_view kName = "Remapping";

        static void Describe(TypeBuilder<Remapping>& type)
        {
            type.Field("replaced", "Remap", &Remapping::Remap)
                .Field("plain", "Plain", &Remapping::Plain);
        }
    };

    template <>
    struct TypeDescription<Stranger>
    {
        static constexpr std::string_view kId = "test.stranger";
        static constexpr std::string_view kName = "Stranger";
    };

    template <>
    struct TypeDescription<Uncompared>
    {
        static constexpr std::string_view kId = "test.uncompared";
        static constexpr std::string_view kName = "Uncompared";

        static bool Read(const nlohmann::ordered_json& j, Uncompared& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const Uncompared& value, ConstAnyPtr);
    };
}

namespace
{
    const FieldInfo& Find(const std::vector<FieldInfo>& fields, std::string_view key)
    {
        const auto found = std::ranges::find(fields, key, &FieldInfo::Key);
        REQUIRE(found != fields.end());
        return *found;
    }

    // Apart from the fixture, so the files are there before the asset manager looks
    struct ProjectFiles
    {
        TempFolder Temp;

        ProjectFiles() { Temp.Write("image.bmp", ""); }
    };

    struct Fixture : ProjectFiles
    {
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        const std::vector<FieldInfo>& Fields = TypeOf<Sample>().Fields;

        [[nodiscard]] nlohmann::ordered_json Write(const Sample& sample) const
        {
            return documents::WriteFields(Fields, &sample, Assets.Context());
        }

        bool Read(const nlohmann::ordered_json& json, Sample& sample) const
        {
            return documents::ReadFields(Fields, json, &sample, Assets.Context(), "test");
        }
    };

    template <typename V>
    concept RuntimeField = requires(RuntimeComponentBuilder& builder, V initial) { builder.Field("a", "A", initial); };
}

// A field is reached by a reference to a value of a type that has JSON and can be compared
static_assert(FieldAccess<int32_t Sample::*, Sample>);
static_assert(!FieldAccess<decltype([](const Sample& sample) { return sample.Count; }), Sample>);
static_assert(!FieldAccess<Links LinksWrapper::*, LinksWrapper>);
static_assert(!FieldValue<Uncompared>);

// And a list or a map of such values
static_assert(FieldValue<std::vector<int32_t>> && FieldValue<std::map<std::string, bool>>);
static_assert(!FieldValue<std::vector<Links>> && !FieldValue<std::map<std::string, Links>>);
static_assert(!FieldValue<std::vector<Uncompared>> && !FieldValue<std::map<std::string, Uncompared>>);
static_assert(!FieldValue<std::vector<bool>>);

// A component with no C++ type only has fields of what a RuntimeValue holds
static_assert(RuntimeField<float> && RuntimeField<EntityID>);
static_assert(!RuntimeField<double> && !RuntimeField<const char*>);

TEST_CASE_METHOD(Fixture, "Every kind of value reads back as it was written", "[value types]")
{
    const TextureID image = Assets.Database().Find<Texture>("image.bmp");
    REQUIRE(image);

    Sample sample;
    sample.Flag = true;
    sample.Count = -7;
    sample.Amount = 0.1f;
    sample.Offset = glm::vec3(1.5f, -2.0f, 0.3f);
    sample.Title = "hello";
    sample.Tint = Color{ glm::vec3(0.5f, 0.25f, 0.125f) };
    sample.Kind = LightType::Spot;
    sample.Image = image;
    sample.Materials = { Assets.Database().Find<Material>("engine/materials/M_Default.mat"), MaterialID{} };
    sample.Textures = { { "ColorMap", image } };
    sample.Values = { { "Single", 0.5f }, { "Pair", glm::vec2(1.0f, 2.0f) }, { "Triple", glm::vec3(1.0f, 2.0f, 3.0f) }, { "Color", { 0.0f, 1.0f, 0.0f, 1.0f } } };
    sample.Owner = EntityID::Generate();

    const nlohmann::ordered_json written = Write(sample);

    CHECK(written.at("flag") == true);
    CHECK(written.at("count") == -7);
    CHECK(written.at("kind") == "spot");
    CHECK(written.at("title") == "hello");

    // Short, rather than what the float is exactly
    CHECK(written.at("amount").dump() == "0.1");

    // A property of one number is a number, and more are a list
    CHECK(written.at("values").at("Single") == 0.5);
    CHECK(written.at("values").at("Pair").size() == 2);
    CHECK(written.at("values").at("Color").size() == 4);

    Sample read;
    REQUIRE(Read(written, read));

    CHECK(read.Flag);
    CHECK(read.Count == -7);
    CHECK(read.Amount == 0.1f);
    CHECK(read.Offset == sample.Offset);
    CHECK(read.Title == "hello");
    CHECK(read.Tint == sample.Tint);
    CHECK(read.Kind == LightType::Spot);
    CHECK(read.Image == image);
    CHECK(read.Materials == sample.Materials);
    CHECK(read.Textures == sample.Textures);
    CHECK(read.Values == sample.Values);
    CHECK(read.Owner == sample.Owner);

    CHECK(Write(read) == written);
}

TEST_CASE_METHOD(Fixture, "A key that isn't there keeps what the member was made as", "[value types]")
{
    Sample read;
    read.Count = 4;

    REQUIRE(Read(nlohmann::ordered_json::object(), read));
    CHECK(read.Count == 4);
}

TEST_CASE_METHOD(Fixture, "What is left out of a file is the empty map and the unset entity", "[value types]")
{
    const nlohmann::ordered_json written = Write(Sample{});

    CHECK_FALSE(written.contains("owner"));
    CHECK_FALSE(written.contains("textures"));
    CHECK_FALSE(written.contains("values"));

    // A list is written, even without any
    CHECK(written.at("materials") == nlohmann::ordered_json::array());
}

TEST_CASE_METHOD(Fixture, "An enum key it doesn't know keeps the default, with a warning", "[value types]")
{
    const LogCounter warnings(LogLevel::Warn, "unknown kind 'laser'");

    Sample read;
    REQUIRE(Read({ { "kind", "laser" } }, read));

    CHECK(read.Kind == LightType::Point);
    CHECK(warnings.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A value of the wrong JSON type fails the document, once", "[value types]")
{
    const LogCounter errors(LogLevel::Error, "Invalid document 'test'");

    Sample read;
    CHECK_FALSE(Read({ { "count", "many" } }, read));
    CHECK_FALSE(Read({ { "materials", "not a list" } }, read));
    CHECK(errors.Count() == 2);
}

TEST_CASE_METHOD(Fixture, "A reference to what isn't there keeps its id, and is written back", "[value types]")
{
    const LogCounter warnings(LogLevel::Warn, "");

    Sample read;
    REQUIRE(Read({ { "image", "gone.bmp" }, { "textures", { { "Slot", "also gone.bmp" } } } }, read));

    REQUIRE(read.Image);
    CHECK(Assets.Database().IsMissing(read.Image));
    CHECK(Assets.Database().GetMissing(read.Image)->Path == "gone.bmp");
    CHECK(read.Textures.at("Slot"));

    CHECK(Write(read).at("image") == "gone.bmp");
    CHECK(warnings.Count() >= 2);
}

TEST_CASE_METHOD(Fixture, "A property that isn't one to sixteen numbers is left out, named in the warning", "[value types]")
{
    const LogCounter sizes(LogLevel::Warn, "Property 'TooLong': unsupported array size 17");
    const LogCounter types(LogLevel::Warn, "Property 'Text': unsupported value type");

    Sample read;
    REQUIRE(Read({ { "values", { { "Fine", 1 }, { "TooLong", { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17 } }, { "Text", "x" }, { "Empty", nlohmann::ordered_json::array() } } } }, read));

    CHECK(read.Values.size() == 1);
    CHECK(read.Values.at("Fine") == MaterialPropertyValue(1.0f));
    CHECK(sizes.Count() == 1);
    CHECK(types.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "Properties are written plainly, and compare by their numbers", "[value types]")
{
    Material material;
    material.Properties["Color"] = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
    material.Properties["Amount"] = 0.5f;

    CHECK(material.Properties.at("Color").Numbers == std::vector<float>{ 0.0f, 0.0f, 1.0f, 1.0f });
    CHECK(material.Properties.at("Amount") == MaterialPropertyValue(0.5f));
    CHECK(material.Properties.at("Amount") != material.Properties.at("Color"));
}

TEST_CASE_METHOD(Fixture, "The walk visits the asset fields, with a map's slot as the place", "[value types]")
{
    nlohmann::ordered_json file = {
        { "image", "image.bmp" },
        { "materials", { "a.mat", "b.mat" } },
        { "textures", { { "ColorMap", "image.bmp" }, { "NormalMap", "image.bmp" } } },
        { "title", "image.bmp" }
    };

    std::vector<std::pair<std::string, std::string>> visits;

    CHECK_FALSE(documents::WalkReferences(file, Fields, Assets.Context(), [&](nlohmann::ordered_json&, const TypeInfo& type, std::string_view place)
    {
        visits.emplace_back(type.Name, std::string(place));
        return false;
    }));

    CHECK(visits == std::vector<std::pair<std::string, std::string>>{
        { "Texture", "" }, { "Material", "" }, { "Material", "" }, { "Texture", "ColorMap" }, { "Texture", "NormalMap" } });

    CHECK(documents::WalkReferences(file, Fields, Assets.Context(), [](nlohmann::ordered_json&, const TypeInfo&, std::string_view) { return true; }));
}

TEST_CASE("The walk goes into the fields of a member struct, and its keys can be nested", "[value types]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const std::vector<FieldInfo>& fields = TypeOf<Wrapper>().Fields;

    Wrapper wrapper;
    wrapper.Inner.Count = 3;
    wrapper.Loose = 2.0f;

    const nlohmann::ordered_json written = documents::WriteFields(fields, &wrapper, assets.Context());
    CHECK(written.at("settings").at("count") == 3);
    CHECK(written.at("loose") == 2.0);

    Wrapper read;
    REQUIRE(documents::ReadFields(fields, written, &read, assets.Context(), "test"));
    CHECK(read.Inner.Count == 3);
    CHECK(read.Loose == 2.0f);

    nlohmann::ordered_json file = { { "settings", { { "image", "x.bmp" } } } };
    int visited = 0;
    documents::WalkReferences(file, fields, assets.Context(), [&](nlohmann::ordered_json&, const TypeInfo&, std::string_view) { ++visited; return false; });
    CHECK(visited == 1);
}

TEST_CASE_METHOD(Fixture, "Retargeting entities reaches a plain id, a list, a map and a member struct, and leaves unset ids", "[value types]")
{
    const EntityID first = EntityID::Generate();
    const EntityID second = EntityID::Generate();
    const EntityID other = EntityID::Generate();

    const std::vector<FieldInfo>& fields = TypeOf<LinksWrapper>().Fields;

    LinksWrapper wrapper;
    wrapper.Inner.Target = first;
    wrapper.Inner.Targets = { first, EntityID{}, other };
    wrapper.Inner.Named = { { "a", first }, { "b", other } };

    const EntityRetarget swap = [&](EntityID id) { return id == first ? second : id; };

    RetargetEntities(fields, &wrapper, Assets.Types(), swap);
    CHECK(wrapper.Inner.Target == second);
    CHECK(wrapper.Inner.Targets == std::vector<EntityID>{ second, EntityID{}, other });
    CHECK(wrapper.Inner.Named.at("a") == second);
    CHECK(wrapper.Inner.Named.at("b") == other);

    SECTION("An unset id is never given to the function")
    {
        int asked = 0;
        const EntityRetarget count = [&](EntityID id) { ++asked; return id; };

        RetargetEntities(fields, &wrapper, Assets.Types(), count);
        CHECK(asked == 5);
    }

    SECTION("An unset id given back clears the reference")
    {
        RetargetEntities(fields, &wrapper, Assets.Types(), [](EntityID) { return EntityID{}; });

        CHECK_FALSE(wrapper.Inner.Target);
        CHECK(wrapper.Inner.Targets == std::vector<EntityID>(3));
    }
}

TEST_CASE_METHOD(Fixture, "Only a field of entity ids retargets", "[value types]")
{
    Sample sample;
    sample.Owner = EntityID::Generate();
    const EntityID after = EntityID::Generate();

    for (const FieldInfo& field : Fields)
        CHECK((&LeafOf(*field.Type) == &TypeOf<EntityID>()) == (field.Key == "owner"));

    RetargetEntities(Fields, &sample, Assets.Types(), [&](EntityID) { return after; });
    CHECK(sample.Owner == after);
}

TEST_CASE_METHOD(Fixture, "Retargeting entities reaches the values of a component registered at runtime", "[value types]")
{
    const TypeInfo* follower = RegisterRuntimeComponent(Runtime.Types(), "follower", "Follower")
        .Field("speed", "Speed", 1.0f)
        .Field("target", "Target", EntityID{})
        .Type();
    REQUIRE(follower);

    SceneEntities entities;
    const Entity entity = entities.Create("Entity", EntityID::Generate(), Entity{});
    entity.Emplace(*follower);

    const EntityID before = EntityID::Generate();
    const EntityID after = EntityID::Generate();

    entity.Patch(*follower, [&](MutAnyPtr component)
    {
        // Pointers to it say the script's type, which isn't RuntimeComponent's
        CHECK(component.Type() == follower);

        static_cast<RuntimeComponent*>(ErasedAccess::Data(component, *follower))->Values[1] = before;
    });

    entity.Patch(*follower, [&](MutAnyPtr component)
    {
        RetargetEntities(follower->Fields, component, Assets.Types(), [&](EntityID) { return after; });
    });

    CHECK(Find(follower->Fields, "target").In(entity.Find(*follower)).As<EntityID>() == after);
}

TEST_CASE_METHOD(Fixture, "Every field compares by its member", "[value types]")
{
    Sample a;
    Sample b;
    b.Count = 3;

    CHECK(Find(Fields, "count").Equal(&a, &a));
    CHECK_FALSE(Find(Fields, "count").Equal(&a, &b));
    CHECK(Find(Fields, "title").Equal(&a, &b));
}

TEST_CASE_METHOD(Fixture, "A field gives its value in the target, and the values it holds in lists and maps", "[value types]")
{
    const TextureID image = Assets.Database().Find<Texture>("image.bmp");

    Sample sample;
    sample.Textures = { { "ColorMap", image }, { "NormalMap", {} } };

    Find(Fields, "count").In(MutAnyPtr(&sample)).As<int32_t>() = 9;
    CHECK(sample.Count == 9);
    CHECK(&Find(Fields, "title").In(ConstAnyPtr(&sample)).As<std::string>() == &sample.Title);

    std::vector<std::pair<std::string, bool>> leaves;
    ForEachLeaf(Find(Fields, "textures").In(ConstAnyPtr(&sample)), [&](ConstAnyPtr leaf, std::string_view place)
    {
        leaves.emplace_back(place, static_cast<bool>(leaf.As<TextureID>()));
    });
    CHECK(leaves == std::vector<std::pair<std::string, bool>>{ { "ColorMap", true }, { "NormalMap", false } });

    // A value that is neither is its own only one
    int visited = 0;
    ForEachLeaf(Find(Fields, "count").In(MutAnyPtr(&sample)), [&](MutAnyPtr leaf, std::string_view) { visited += leaf.As<int32_t>(); });
    CHECK(visited == 9);

    CHECK(&LeafOf(*Find(Fields, "materials").Type) == &TypeOf<MaterialID>());
}

TEST_CASE_METHOD(Fixture, "An asset is dropped on a value that holds one, or on a list's first", "[value types]")
{
    const auto dropped = [&](std::string_view key) { return DropReferenceOf(*Find(Fields, key).Type); };

    REQUIRE(dropped("image"));
    CHECK(dropped("image")->Asset == &TypeOf<Texture>());
    REQUIRE(dropped("materials"));
    CHECK(dropped("materials")->Asset == &TypeOf<Material>());
    CHECK_FALSE(dropped("amount"));

    // A map of assets has references, but no first one to set
    CHECK_FALSE(dropped("textures"));
}

TEST_CASE("A list of a type with JSON of its own is written as its elements are", "[value types]")
{
    const std::vector<MaterialPropertyValue> values{ 1.0f, glm::vec2(0.5f, 2.0f) };
    const JsonHooks& json = *TypeOf<std::vector<MaterialPropertyValue>>().Json;

    const std::optional<nlohmann::ordered_json> written = json.Write(&values, {});
    REQUIRE(written);
    CHECK(*written == nlohmann::ordered_json::array({ 1.0, { 0.5, 2.0 } }));

    std::vector<MaterialPropertyValue> read;
    CHECK(json.Read(*written, &read, FieldReadContext{}));
    CHECK(read == values);
}

TEST_CASE_METHOD(Fixture, "A field only works on the type that owns it, and logs for another", "[value types]")
{
    const FieldInfo& count = Find(Fields, "count");
    CHECK(count.Owner == &TypeOf<Sample>());

    const LogCounter errors(LogLevel::Error, "is needed");

    Stranger stranger;
    Sample sample;
    const DocumentContext context = Assets.Context();

    CHECK_FALSE(count.Write(&stranger, &context));
    CHECK_FALSE(count.Read(nlohmann::ordered_json(5), &stranger, FieldReadContext{ &context, "test", "count" }));
    CHECK_FALSE(count.Equal(&sample, &stranger));
    CHECK(errors.Count() == 3);

    // A pointer of no type is no sample either
    CHECK_FALSE(count.Write(ConstAnyPtr(), &context));
    CHECK(errors.Count() == 4);
}

TEST_CASE("Fields reached by a function are the type's that declares them, and reach through it", "[value types]")
{
    const TypeInfo& type = TypeOf<Wrapper>();
    REQUIRE(type.Fields.size() == 3);

    // Every one is a field of the wrapper, whichever struct its member is in
    for (const FieldInfo& field : type.Fields)
        CHECK(field.Owner == &type);

    Wrapper wrapper;
    wrapper.Inner.Count = 5;
    CHECK(type.Fields[1].In(MutAnyPtr(&wrapper)).TryAs<int32_t>() == &wrapper.Inner.Count);

    Wrapper other;
    CHECK_FALSE(type.Fields[1].Equal(&wrapper, &other));
    CHECK(type.Fields[0].Equal(&wrapper, &other));
}

TEST_CASE_METHOD(Fixture, "A remap of outputs is written as a map of references, with null for none, and visits them", "[value types]")
{
    const std::vector<FieldInfo>& fields = TypeOf<Remapping>().Fields;

    const MaterialID material = Assets.Database().Find<Material>("engine/materials/M_Default.mat");

    Remapping remapping;
    remapping.Remap.Assets = { { "stone", material } };
    remapping.Plain = remapping.Remap.Assets;

    const nlohmann::ordered_json written = documents::WriteFields(fields, &remapping, Assets.Context());
    CHECK(written.at("replaced") == written.at("plain"));

    Remapping read;
    REQUIRE(documents::ReadFields(fields, written, &read, Assets.Context(), "test"));
    CHECK(read.Remap == remapping.Remap);

    std::vector<AssetID> visited;
    std::vector<std::string> places;
    nlohmann::ordered_json rows = written;
    documents::WalkReferences(rows, fields, Assets.Context(), [&](nlohmann::ordered_json&, const TypeInfo& type, std::string_view place)
    {
        CHECK(&type == &TypeOf<Material>());
        places.emplace_back(place);
        return false;
    });
    CHECK(places == std::vector<std::string>{ "stone", "stone" });

    const std::span<const FieldInfo> replaced(&Find(fields, "replaced"), 1);
    const auto collect = [&](AssetID id) { visited.push_back(id); };

    documents::ForEachReference(replaced, &remapping, Assets.Context(), collect);
    CHECK(visited == std::vector{ AssetID(material) });

    SECTION("None is an entry that is null, and no entry stays missing")
    {
        remapping.Remap.Assets = { { "stone", material }, { "wood", {} } };

        const nlohmann::ordered_json both = documents::WriteFields(fields, &remapping, Assets.Context());
        REQUIRE(both.at("replaced").contains("wood"));
        CHECK(both.at("replaced").at("wood").is_null());
        CHECK_FALSE(both.at("replaced").contains("glass"));

        Remapping again;
        REQUIRE(documents::ReadFields(fields, both, &again, Assets.Context(), "test"));
        CHECK(again.Remap == remapping.Remap);
        CHECK(again.Remap.Assets.contains("wood"));
        CHECK_FALSE(again.Remap.Assets.at("wood"));
        CHECK_FALSE(again.Remap.Assets.contains("glass"));

        visited.clear();
        documents::ForEachReference(replaced, &remapping, Assets.Context(), collect);
        CHECK(visited == std::vector{ AssetID(material) });
    }
}
