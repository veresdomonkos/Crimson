#include <catch2/catch_test_macros.hpp>

#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/renderer/light.hpp>
#include <crimson/types/type_builder.hpp>
#include <crimson/types/value_types.hpp>

#include "support/log_counter.hpp"

namespace
{
    // A struct that is a field's value, by the one line that says so
    struct Shelf
    {
        std::string Label;
        std::vector<crimson::EntityID> Books;
        int Dust = 0; // isn't a field
    };

    struct Library
    {
        std::map<std::string, std::vector<Shelf>> Rooms;
        std::unordered_map<std::string, float> Prices;
        Shelf Desk;
    };
}

namespace crimson
{
    template <>
    struct TypeDescription<Shelf>
    {
        static constexpr std::string_view kId = "test.shelf";
        static constexpr std::string_view kName = "Shelf";
        static constexpr ValueKind kKind = ValueKind::Struct;

        static void Describe(TypeBuilder<Shelf>& type) { type.Field("label", "Label", &Shelf::Label).Field("books", "Books", &Shelf::Books); }
    };

    template <>
    struct TypeDescription<Library>
    {
        static constexpr std::string_view kId = "test.library";
        static constexpr std::string_view kName = "Library";

        static void Describe(TypeBuilder<Library>& type)
        {
            type.Field("rooms", "Rooms", &Library::Rooms).Field("prices", "Prices", &Library::Prices).Field("desk", "Desk", &Library::Desk);
        }
    };
}

using namespace crimson;
using crimson::tests::LogCounter;

namespace
{
    template <typename T>
    void CheckEqual(const T& value, const T& other)
    {
        const T same = value;

        INFO(TypeOf<T>().Name);
        CHECK(Equal(&value, &same));
        CHECK_FALSE(Equal(&value, &other));
    }

    Library Filled()
    {
        Library library;
        library.Rooms["east"] = { Shelf{ .Label = "a", .Books = { EntityID::Generate(), {} } }, Shelf{ .Label = "b" } };
        library.Rooms["west"] = { Shelf{ .Label = "c", .Books = { EntityID::Generate() } } };
        library.Prices = { { "small", 1.0f }, { "large", 2.0f } };
        library.Desk.Label = "desk";
        return library;
    }
}

TEST_CASE("Values of every kind are equal when what they hold is", "[values]")
{
    CheckEqual(true, false);
    CheckEqual(int32_t{ 3 }, int32_t{ 4 });
    CheckEqual(0.5f, 0.25f);
    CheckEqual(glm::vec3(1.0f), glm::vec3(1.0f, 1.0f, 2.0f));
    CheckEqual(glm::vec4(1.0f), glm::vec4(1.0f, 1.0f, 1.0f, 2.0f));
    CheckEqual(Color{ glm::vec3(1.0f) }, Color{ glm::vec3(0.5f) });
    CheckEqual(std::string("a"), std::string("b"));
    CheckEqual(LightType::Spot, LightType::Point);
    CheckEqual(EntityID::Generate(), EntityID::Generate());
    CheckEqual(std::vector<float>{ 1.0f, 2.0f }, std::vector<float>{ 1.0f, 3.0f });
    CheckEqual(std::vector<float>{ 1.0f, 2.0f }, std::vector<float>{ 1.0f });
    CheckEqual(std::map<std::string, float>{ { "a", 1.0f } }, std::map<std::string, float>{ { "a", 2.0f } });
    CheckEqual(std::map<std::string, float>{ { "a", 1.0f } }, std::map<std::string, float>{ { "b", 1.0f } });
    CheckEqual(std::unordered_map<std::string, float>{ { "a", 1.0f } }, std::unordered_map<std::string, float>{});
}

TEST_CASE("Equal goes into what is nested, and counts only fields", "[values]")
{
    const Library library = Filled();
    Library other = library;
    CHECK(Equal(&library, &other));

    other.Rooms["east"][1].Dust = 5;
    CHECK(Equal(&library, &other));

    other.Rooms["east"][1].Label = "changed";
    CHECK_FALSE(Equal(&library, &other));

    other = library;
    other.Desk.Books.push_back({});
    CHECK_FALSE(Equal(&library, &other));
}

TEST_CASE("Values of two types aren't equal, which is logged, and neither is nothing", "[values]")
{
    const LogCounter errors(LogLevel::Error, "is needed");
    const float number = 1.0f;
    const int32_t count = 1;

    CHECK_FALSE(Equal(&number, ConstAnyPtr()));
    CHECK_FALSE(Equal(ConstAnyPtr(), ConstAnyPtr()));
    CHECK(errors.Count() == 0);

    CHECK_FALSE(Equal(&number, &count));
    CHECK(errors.Count() == 1);
}

TEST_CASE("Each single value is visited, through structs in lists in maps, and can be changed", "[values]")
{
    Library library = Filled();

    std::vector<std::string> labels;
    int ids = 0;

    ForEachSingle(ConstAnyPtr(&library), [&](ConstAnyPtr single)
    {
        if (const auto* text = single.TryAs<std::string>())
            labels.push_back(*text);

        ids += single.Type()->Kind == ValueKind::Entity;
    });

    CHECK(labels == std::vector<std::string>{ "a", "b", "c", "desk" });
    CHECK(ids == 3); // the unset one too

    ForEachSingle(MutAnyPtr(&library), [](MutAnyPtr single)
    {
        if (auto* text = single.TryAs<std::string>())
            *text += "!";
        else if (auto* price = single.TryAs<float>())
            *price *= 2.0f;
    });

    CHECK(library.Rooms.at("east")[1].Label == "b!");
    CHECK(library.Rooms.at("west")[0].Label == "c!");
    CHECK(library.Desk.Label == "desk!");
    CHECK(library.Prices.at("large") == 4.0f);

    // A single value is its own only one
    int visited = 0;
    ForEachSingle(ConstAnyPtr(&library.Desk.Label), [&](ConstAnyPtr) { ++visited; });
    CHECK(visited == 1);
}

TEST_CASE("A map's keys are sorted, whichever map it is", "[values]")
{
    const std::unordered_map<std::string, float> prices = { { "pear", 1.0f }, { "apple", 2.0f }, { "zucchini", 3.0f }, { "banana", 4.0f } };
    const MapAccess& map = TypeOf<std::unordered_map<std::string, float>>().Map;

    CHECK(map.Keys(&prices) == std::vector<std::string>{ "apple", "banana", "pear", "zucchini" });
    CHECK(map.Find(&prices, "apple").As<float>() == 2.0f);
    CHECK_FALSE(map.Find(&prices, "plum"));
}

TEST_CASE("A map's element is found or made, and erased", "[values]")
{
    std::map<std::string, float> prices = { { "pear", 1.0f } };
    const MapAccess& map = TypeOf<std::map<std::string, float>>().Map;

    CHECK(map.Insert(&prices, "pear").As<float>() == 1.0f);
    CHECK(map.Insert(&prices, "plum").As<float>() == 0.0f);

    map.Erase(&prices, "pear");
    CHECK(prices == std::map<std::string, float>{ { "plum", 0.0f } });
}
