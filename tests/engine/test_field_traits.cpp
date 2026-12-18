#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/project/project_runtime.hpp>
#include <crimson/asset_manager/assets/material.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/asset_manager/assets/texture.hpp>
#include <crimson/asset_manager/field_builder.hpp>
#include <crimson/renderer/light.hpp>
#include <crimson/types/type_builder.hpp>

#include "support/engine_resources.hpp"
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

    std::vector<FieldInfo> SampleFields()
    {
        std::vector<FieldInfo> fields;
        FieldBuilder<Sample> builder(fields);

        builder.Field("flag", "Flag", &Sample::Flag)
            .Field("count", "Count", &Sample::Count, { .Range = std::pair(0.0f, 9.0f), .Speed = 1.0f })
            .Field("amount", "Amount", &Sample::Amount)
            .Field("offset", "Offset", &Sample::Offset, { .Uniform = true })
            .Field("title", "Title", &Sample::Title)
            .Field("tint", "Tint", &Sample::Tint)
            .Field("kind", "Kind", &Sample::Kind)
            .Field("image", "Image", &Sample::Image, { .SpawnsFrom = true })
            .Field("materials", "Materials", &Sample::Materials, { .Element = { .DropTarget = true }, .Entries = [](const Sample& sample, const AssetManager&)
            {
                std::vector<ListEntry<MaterialID>> entries;
                for (size_t index = 0; index < sample.Materials.size() + 1; ++index)
                    entries.push_back({ "Slot " + std::to_string(index), {} });
                return entries;
            } })
            .Field("textures", "Textures", &Sample::Textures)
            .Field("values", "Values", &Sample::Values)
            .Field("owner", "Owner", &Sample::Owner);

        return fields;
    }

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
        ProjectRuntime Runtime{ tests::GetEngineResources(), Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        std::vector<FieldInfo> Fields = SampleFields();

        [[nodiscard]] nlohmann::ordered_json Write(const Sample& sample) const
        {
            return documents::WriteFields(Fields, &sample, Assets.Context());
        }

        bool Read(const nlohmann::ordered_json& json, Sample& sample) const
        {
            return documents::ReadFields(Fields, json, &sample, Assets.Context(), "test");
        }
    };

    // The widgets of a test, which only note what they were asked for
    struct Calls
    {
        std::vector<std::string> Seen;
        std::vector<size_t> Entries;

        [[nodiscard]] FieldWidgets Widgets(const AssetManager& assets)
        {
            FieldWidgets widgets;
            widgets.Assets = &assets;

            widgets.Checkbox = [this](std::string_view label, bool&, bool reset) { Seen.push_back("checkbox " + std::string(label) + " reset " + (reset ? "on" : "off")); return false; };
            widgets.Int = [this](std::string_view label, int32_t&, const NumberHints& hints, int32_t reset) { Seen.push_back("int " + std::string(label) + " speed " + std::to_string(static_cast<int>(hints.Speed)) + " max " + std::to_string(static_cast<int>(hints.Range->second)) + " reset " + std::to_string(reset)); return false; };
            widgets.Float = [this](std::string_view label, float&, const NumberHints&, float) { Seen.push_back("float " + std::string(label)); return false; };
            widgets.Vec3 = [this](std::string_view label, glm::vec3&, const Vec3Hints& hints, const glm::vec3&) { Seen.push_back("vec3 " + std::string(label) + (hints.Uniform ? " uniform" : "")); return false; };
            widgets.Color = [this](std::string_view label, Color&, const Color&) { Seen.push_back("color " + std::string(label)); return false; };
            widgets.Text = [this](std::string_view label, std::string&, const std::string&) { Seen.push_back("text " + std::string(label)); return false; };
            widgets.Choice = [this](std::string_view label, size_t& index, std::span<const EnumName> names, size_t reset) { Seen.push_back("choice " + std::string(label) + " of " + std::to_string(names.size()) + " at " + std::to_string(index) + " reset " + std::to_string(reset)); return false; };
            widgets.Asset = [this, &assets](std::string_view label, AssetID&, AssetType type, AssetID, AssetID, bool) { Seen.push_back("asset " + std::string(label) + " " + std::string(assets.Types().NameOf(type))); return false; };
            widgets.List = [this](std::string_view label, size_t count, const std::function<bool()>& entries) { Seen.push_back("list " + std::string(label) + " of " + std::to_string(count)); return entries(); };
            widgets.Entity = [this](std::string_view label, EntityID&) { Seen.push_back("entity " + std::string(label)); return false; };
            widgets.Entry = [this](size_t index, const std::function<bool()>& draw) { Entries.push_back(index); return draw(); };
            return widgets;
        }
    };
}

TEST_CASE_METHOD(Fixture, "Every kind of value reads back as it was written", "[field traits]")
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

TEST_CASE_METHOD(Fixture, "A key that isn't there keeps what the member was made as", "[field traits]")
{
    Sample read;
    read.Count = 4;

    REQUIRE(Read(nlohmann::ordered_json::object(), read));
    CHECK(read.Count == 4);
}

TEST_CASE_METHOD(Fixture, "What is left out of a file is the empty map and the unset entity", "[field traits]")
{
    const nlohmann::ordered_json written = Write(Sample{});

    CHECK_FALSE(written.contains("owner"));
    CHECK_FALSE(written.contains("textures"));
    CHECK_FALSE(written.contains("values"));

    // A list is written, even without any
    CHECK(written.at("materials") == nlohmann::ordered_json::array());
}

TEST_CASE_METHOD(Fixture, "An enum key it doesn't know keeps the default, with a warning", "[field traits]")
{
    const LogCounter warnings(LogLevel::Warn, "unknown kind 'laser'");

    Sample read;
    REQUIRE(Read({ { "kind", "laser" } }, read));

    CHECK(read.Kind == LightType::Point);
    CHECK(warnings.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A value of the wrong JSON type fails the document, once", "[field traits]")
{
    const LogCounter errors(LogLevel::Error, "Invalid document 'test'");

    Sample read;
    CHECK_FALSE(Read({ { "count", "many" } }, read));
    CHECK_FALSE(Read({ { "materials", "not a list" } }, read));
    CHECK(errors.Count() == 2);
}

TEST_CASE_METHOD(Fixture, "A reference to what isn't there keeps its id, and is written back", "[field traits]")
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

TEST_CASE_METHOD(Fixture, "A property that isn't one to four numbers is left out, named in the warning", "[field traits]")
{
    const LogCounter sizes(LogLevel::Warn, "Property 'TooLong': unsupported array size 5");
    const LogCounter types(LogLevel::Warn, "Property 'Text': unsupported value type");

    Sample read;
    REQUIRE(Read({ { "values", { { "Fine", 1 }, { "TooLong", { 1, 2, 3, 4, 5 } }, { "Text", "x" }, { "Empty", nlohmann::ordered_json::array() } } } }, read));

    CHECK(read.Values.size() == 1);
    CHECK(read.Values.at("Fine") == MaterialPropertyValue(1.0f));
    CHECK(sizes.Count() == 1);
    CHECK(types.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "Properties are written plainly, and compare by their numbers", "[field traits]")
{
    Material material;
    material.Properties["Color"] = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
    material.Properties["Amount"] = 0.5f;

    CHECK(material.Properties.at("Color").Numbers == std::vector<float>{ 0.0f, 0.0f, 1.0f, 1.0f });
    CHECK(material.Properties.at("Amount") == MaterialPropertyValue(0.5f));
    CHECK(material.Properties.at("Amount") != material.Properties.at("Color"));
}

TEST_CASE_METHOD(Fixture, "The walk visits the asset fields, with a map's slot as the place", "[field traits]")
{
    nlohmann::ordered_json file = {
        { "image", "image.bmp" },
        { "materials", { "a.mat", "b.mat" } },
        { "textures", { { "ColorMap", "image.bmp" }, { "NormalMap", "image.bmp" } } },
        { "title", "image.bmp" }
    };

    std::vector<std::pair<std::string, std::string>> visits;

    CHECK_FALSE(documents::WalkReferences(file, Fields, Assets.Context(), [&](nlohmann::ordered_json&, AssetType type, std::string_view place)
    {
        visits.emplace_back(std::string(Assets.Types().NameOf(type)), std::string(place));
        return false;
    }));

    CHECK(visits == std::vector<std::pair<std::string, std::string>>{
        { "Texture", "" }, { "Material", "" }, { "Material", "" }, { "Texture", "ColorMap" }, { "Texture", "NormalMap" } });

    CHECK(documents::WalkReferences(file, Fields, Assets.Context(), [](nlohmann::ordered_json&, AssetType, std::string_view) { return true; }));
}

TEST_CASE("The walk goes into the fields of a member struct, and its keys can be nested", "[field traits]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(tests::GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    std::vector<FieldInfo> fields;
    FieldBuilder<Wrapper> builder(fields);
    builder.In(&Wrapper::Inner, [](FieldBuilder<Sample>& inner)
    {
        inner.Field("settings.image", "Image", &Sample::Image).Field("settings.count", "Count", &Sample::Count);
    });
    builder.Field("loose", "Loose", &Wrapper::Loose);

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
    documents::WalkReferences(file, fields, assets.Context(), [&](nlohmann::ordered_json&, AssetType, std::string_view) { ++visited; return false; });
    CHECK(visited == 1);
}

TEST_CASE_METHOD(Fixture, "Retargeting entities reaches a plain id, a list, a map and a member struct, and leaves unset ids", "[field traits]")
{
    const EntityID first = EntityID::Generate();
    const EntityID second = EntityID::Generate();
    const EntityID other = EntityID::Generate();

    std::vector<FieldInfo> fields;
    FieldBuilder<LinksWrapper> builder(fields);
    builder.In(&LinksWrapper::Inner, [](FieldBuilder<Links>& inner)
    {
        inner.Field("target", "Target", &Links::Target)
            .Field("targets", "Targets", &Links::Targets)
            .Field("named", "Named", &Links::Named);
    });

    LinksWrapper wrapper;
    wrapper.Inner.Target = first;
    wrapper.Inner.Targets = { first, EntityID{}, other };
    wrapper.Inner.Named = { { "a", first }, { "b", other } };

    const EntityRetarget swap = [&](EntityID id) { return id == first ? second : id; };

    bool changed = false;
    for (const FieldInfo& field : fields)
        changed = field.RetargetEntities(&wrapper, Assets.Types(), swap) || changed;

    CHECK(changed);
    CHECK(wrapper.Inner.Target == second);
    CHECK(wrapper.Inner.Targets == std::vector<EntityID>{ second, EntityID{}, other });
    CHECK(wrapper.Inner.Named.at("a") == second);
    CHECK(wrapper.Inner.Named.at("b") == other);

    SECTION("Nothing to change says so, and an unset id is never given to the function")
    {
        int asked = 0;
        const EntityRetarget count = [&](EntityID id) { ++asked; return id; };

        bool again = false;
        for (const FieldInfo& field : fields)
            again = field.RetargetEntities(&wrapper, Assets.Types(), count) || again;

        CHECK_FALSE(again);
        CHECK(asked == 5);
    }

    SECTION("An unset id given back clears the reference")
    {
        for (const FieldInfo& field : fields)
            field.RetargetEntities(&wrapper, Assets.Types(), [](EntityID) { return EntityID{}; });

        CHECK_FALSE(wrapper.Inner.Target);
        CHECK(wrapper.Inner.Targets == std::vector<EntityID>(3));
    }
}

TEST_CASE_METHOD(Fixture, "Only a field of entity ids retargets, and it says so", "[field traits]")
{
    Sample sample;
    sample.Owner = EntityID::Generate();

    for (const FieldInfo& field : Fields)
    {
        if (field.Key != "owner")
            CHECK_FALSE(field.RetargetEntities(&sample, Assets.Types(), [](EntityID) { return EntityID::Generate(); }));
    }

    CHECK(Find(Fields, "owner").RetargetEntities(&sample, Assets.Types(), [](EntityID) { return EntityID::Generate(); }));
}

TEST_CASE_METHOD(Fixture, "Retargeting entities reaches the values of a component registered at runtime", "[field traits]")
{
    const TypeRegistration* follower = Runtime.Types().RegisterRuntimeComponent("follower", "Follower")
        .Field("speed", "Speed", 1.0f)
        .Field("target", "Target", EntityID{})
        .Type();
    REQUIRE(follower);

    SceneEntities entities;
    const Entity entity = entities.Create("Entity", EntityID::Generate(), Entity{});
    follower->Component->Add(entity);

    const EntityID before = EntityID::Generate();
    const EntityID after = EntityID::Generate();
    static_cast<RuntimeComponent*>(follower->Component->Get(entity))->Values[1] = before;

    bool changed = false;
    for (const FieldInfo& field : follower->Fields)
        changed = field.RetargetEntities(follower->Component->Get(entity), Assets.Types(), [&](EntityID) { return after; }) || changed;

    CHECK(changed);
    CHECK(std::get<EntityID>(static_cast<RuntimeComponent*>(follower->Component->Get(entity))->Values[1]) == after);
}

TEST_CASE_METHOD(Fixture, "Only component fields compare, and only asset fields can be dropped on", "[field traits]")
{
    for (const FieldInfo& field : Fields)
        CHECK_FALSE(field.Equal);

    REQUIRE(Find(Fields, "image").Drop);
    CHECK(Find(Fields, "image").Drop->SpawnsFrom);
    CHECK(Find(Fields, "image").Drop->Type.Is<Texture>());

    REQUIRE(Find(Fields, "materials").Drop);
    CHECK(Find(Fields, "materials").Drop->DropTarget);
    CHECK(Find(Fields, "materials").Drop->Type.Is<Material>());

    CHECK_FALSE(Find(Fields, "amount").Drop);
    CHECK_FALSE(Find(Fields, "kind").Drop);
    CHECK_FALSE(Find(Fields, "textures").Drop);
}

TEST_CASE_METHOD(Fixture, "A list's entries size the list in what it drops on", "[field traits]")
{
    Sample sample;
    const MaterialID material = Assets.Database().Find<Material>("engine/materials/M_Default.mat");

    // One more than it holds, as the entries say
    REQUIRE(Find(Fields, "materials").Drop->Assign(&sample, material, Assets));
    CHECK(sample.Materials == std::vector{ material });
}

TEST_CASE_METHOD(Fixture, "Each value is drawn with the widget of its type, and the hints and reset it has", "[field traits]")
{
    Sample sample;
    Calls calls;
    const FieldWidgets widgets = calls.Widgets(Assets);

    for (const FieldInfo& field : Fields)
    {
        if (field.Key != "textures" && field.Key != "values")
            CHECK_FALSE(field.Draw(&sample, widgets));
    }

    // Nothing is drawn for what the Inspector doesn't show
    CHECK_FALSE(Find(Fields, "textures").Draw(&sample, widgets));
    CHECK_FALSE(Find(Fields, "values").Draw(&sample, widgets));

    REQUIRE(calls.Seen.size() == 11);
    CHECK(calls.Seen[0] == "checkbox Flag reset off");
    CHECK(calls.Seen[1] == "int Count speed 1 max 9 reset 0");
    CHECK(calls.Seen[2] == "float Amount");
    CHECK(calls.Seen[3] == "vec3 Offset uniform");
    CHECK(calls.Seen[4] == "text Title");
    CHECK(calls.Seen[5] == "color Tint");
    CHECK(calls.Seen[6] == "choice Kind of 3 at 1 reset 1");
    CHECK(calls.Seen[7] == "asset Image Texture");
    CHECK(calls.Seen[8] == "list Materials of 1");
    CHECK(calls.Seen[9] == "asset Slot 0 Material");
    CHECK(calls.Seen[10] == "entity Owner");

    CHECK(calls.Entries == std::vector<size_t>{ 0 });
}

TEST_CASE_METHOD(Fixture, "An enum is drawn at its index, and a new choice sets it", "[field traits]")
{
    Sample sample;
    sample.Kind = LightType::Directional;

    FieldWidgets widgets;
    widgets.Choice = [](std::string_view, size_t& index, std::span<const EnumName>, size_t)
    {
        index = 2;
        return true;
    };

    CHECK(Find(Fields, "kind").Draw(&sample, widgets));
    CHECK(sample.Kind == LightType::Spot);
}

TEST_CASE_METHOD(Fixture, "A list is sized to its entries only when something in it changed", "[field traits]")
{
    Sample sample;
    const MaterialID material = Assets.Database().Find<Material>("engine/materials/M_Default.mat");

    Calls calls;
    FieldWidgets widgets = calls.Widgets(Assets);

    CHECK_FALSE(Find(Fields, "materials").Draw(&sample, widgets));
    CHECK(sample.Materials.empty());

    widgets.Asset = [&](std::string_view, AssetID& id, AssetType, AssetID, AssetID, bool)
    {
        id = material;
        return true;
    };

    CHECK(Find(Fields, "materials").Draw(&sample, widgets));
    CHECK(sample.Materials == std::vector{ material });
}

namespace
{
    struct Remapping
    {
        SubAssetRemap<Material> Remap;
        std::map<std::string, MaterialID> Plain;
    };
}

TEST_CASE_METHOD(Fixture, "A remap of outputs is written as a map of references, with null for none, and visits them", "[field traits]")
{
    std::vector<FieldInfo> fields;
    FieldBuilder<Remapping>(fields)
        .Field("replaced", "Remap", &Remapping::Remap)
        .Field("plain", "Plain", &Remapping::Plain);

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
    Find(fields, "replaced").ForEachReference(&remapping, Assets.Context(), [&](AssetID id) { visited.push_back(id); });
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
        Find(fields, "replaced").ForEachReference(&remapping, Assets.Context(), [&](AssetID id) { visited.push_back(id); });
        CHECK(visited == std::vector{ AssetID(material) });
    }
}

TEST_CASE("A remap draws a row for each output of its type that the owner's import made", "[field traits]")
{
    const TempFolder temp;
    temp.Write("model.obj", "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl stone\nf 1 2 3\nusemtl wood\nf 1 2 3\n");
    temp.Write("model.mtl", "newmtl stone\nKd 1 1 1\n\nnewmtl wood\nKd 1 0 0\n");
    temp.Write("own.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path());
    const AssetManager& assets = runtime.Assets();
    const AssetID mesh = assets.Database().FindId("model.obj");
    const MaterialID own = assets.Database().Find<Material>("own.mat");
    const FieldInfo& field = Find(runtime.Types().Find<ObjImporter>()->Fields, "materials");

    ObjImporter settings;
    Calls calls;
    FieldWidgets widgets = calls.Widgets(assets);

    // Without an owner, there is nothing to make rows of
    CHECK_FALSE(field.Draw(&settings, widgets));
    CHECK(calls.Seen.empty());

    widgets.Owner = mesh;
    CHECK_FALSE(field.Draw(&settings, widgets));
    CHECK(calls.Seen == std::vector<std::string>{ "list Materials of 2", "asset stone Material", "asset wood Material" });

    SECTION("A row with no entry shows the output's own sub-asset, and an empty one is none")
    {
        std::vector<std::pair<AssetID, AssetID>> shown; // what each row starts with, and what it resets to
        widgets.Asset = [&](std::string_view, AssetID& id, AssetType, AssetID empty, AssetID reset, bool)
        {
            shown.emplace_back(id, reset);
            CHECK_FALSE(empty);
            return false;
        };

        settings.Materials.Assets = { { "wood", {} } };

        CHECK_FALSE(field.Draw(&settings, widgets));
        REQUIRE(shown.size() == 2);
        CHECK(shown[0] == std::pair{ AssetID::FromName(mesh, "stone"), AssetID::FromName(mesh, "stone") });
        CHECK(shown[1] == std::pair{ AssetID{}, AssetID::FromName(mesh, "wood") });
    }

    SECTION("Picking none stores an empty entry")
    {
        widgets.Asset = [&](std::string_view label, AssetID& id, AssetType, AssetID, AssetID, bool)
        {
            if (label == "wood")
                id = {};

            return label == "wood";
        };

        CHECK(field.Draw(&settings, widgets));
        CHECK(settings.Materials.Assets == std::map<std::string, MaterialID>{ { "wood", {} } });
    }

    SECTION("Resetting a row erases its entry")
    {
        settings.Materials.Assets = { { "wood", {} }, { "stone", own } };

        widgets.Asset = [&](std::string_view label, AssetID& id, AssetType, AssetID, AssetID reset, bool)
        {
            if (label == "wood")
                id = reset;

            return label == "wood";
        };

        CHECK(field.Draw(&settings, widgets));
        CHECK(settings.Materials.Assets == std::map<std::string, MaterialID>{ { "stone", own } });
    }

    SECTION("Picking another material sets the row")
    {
        widgets.Asset = [&](std::string_view label, AssetID& id, AssetType, AssetID, AssetID, bool)
        {
            if (label == "wood")
                id = own;

            return label == "wood";
        };

        CHECK(field.Draw(&settings, widgets));
        CHECK(settings.Materials.Assets == std::map<std::string, MaterialID>{ { "wood", own } });
    }

    SECTION("Picking the output's own sub-asset erases its entry")
    {
        settings.Materials.Assets = { { "wood", own } };

        widgets.Asset = [&](std::string_view label, AssetID& id, AssetType, AssetID, AssetID, bool)
        {
            if (label == "wood")
                id = AssetID::FromName(mesh, "wood");

            return label == "wood";
        };

        CHECK(field.Draw(&settings, widgets));
        CHECK(settings.Materials.Assets.empty());
    }
}
