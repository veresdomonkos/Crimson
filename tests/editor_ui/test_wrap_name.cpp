#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "text_line.hpp"

namespace ui = crimson::editor::ui;

// Each letter as wide as one, also one of several bytes
static float Letters(std::string_view text)
{
    return static_cast<float>(std::ranges::count_if(text, [](char byte) { return (static_cast<unsigned char>(byte) & 0xC0) != 0x80; }));
}

static std::vector<std::string> Wrap(std::string_view name, float width, int lines = 2)
{
    return ui::WrapName(name, width, lines, Letters);
}

using Lines = std::vector<std::string>;

TEST_CASE("A name breaks after a mark or before a capital only where the first line stays half full", "[wrap name]")
{
    CHECK(Wrap("bunny", 9.0f) == Lines{ "bunny" });
    CHECK(Wrap("S_DebugNormals", 9.0f) == Lines{ "S_Debug", "Normals" });
    CHECK(Wrap("stone_floor", 8.0f) == Lines{ "stone_", "floor" });
    CHECK(Wrap("Wet Stone", 6.0f) == Lines{ "Wet", "Stone" });

    // After the "_" would leave only "S_"
    CHECK(Wrap("S_abcdefghij", 8.0f) == Lines{ "S_abcdef", "ghij" });
}

TEST_CASE("A last line that is too long is cut in the middle and keeps the end", "[wrap name]")
{
    CHECK(Wrap("wet_stone_floor_of_the_courtyard_02", 10.0f) == Lines{ "wet_stone_", "floor\xE2\x80\xA6" "d_02" });
    CHECK(Wrap("abcdefghij", 5.0f, 1) == Lines{ "ab\xE2\x80\xA6ij" });

    // Never inside a letter of several bytes
    CHECK(Wrap("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 3.0f, 1) == Lines{ "\xC3\xA9\xE2\x80\xA6\xC3\xA9" });
}
