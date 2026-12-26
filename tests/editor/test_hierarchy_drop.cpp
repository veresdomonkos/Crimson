#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <vector>

#include "crimson/editor/panels/hierarchy_drop.hpp"

using namespace crimson::editor;
using hierarchy_drop::Aim;
using hierarchy_drop::Hover;
using hierarchy_drop::Row;
using hierarchy_drop::Target;

namespace
{
    constexpr float kRow = 24.0f;
    constexpr int kRoot = 0, kFloor = 1, kLights = 2, kSun = 3, kBlue = 4, kBlueChild = 5, kCamera = 6;

    // demo, Floor, Lights (Sun, Blue (Child)), Camera
    std::vector<Row> Tree()
    {
        return { { .Depth = 0 }, { .Depth = 1 }, { .Depth = 1 }, { .Depth = 2 }, { .Depth = 2 }, { .Depth = 3 }, { .Depth = 1 } };
    }

    // The rows of an entity and what is under it are what is dragged
    std::vector<Row> Dragging(int row)
    {
        std::vector<Row> rows = Tree();
        rows[row].Dragged = true;
        for (size_t i = row + 1; i < rows.size() && rows[i].Depth > rows[row].Depth; ++i)
            rows[i].Dragged = true;

        return rows;
    }

    // Within a row, from its top
    std::optional<Target> At(const std::vector<Row>& rows, int row, float within, int depth = 1, bool between = true)
    {
        Hover hover;
        return hierarchy_drop::Choose(rows, { .Y = row * kRow + within, .RowHeight = kRow, .Depth = depth, .Between = between }, hover);
    }

    struct Placed
    {
        bool Into;
        int Parent;
        int After;
        int Depth;

        bool operator==(const Placed&) const = default;
    };

    std::optional<Placed> Of(const std::optional<Target>& target)
    {
        if (!target)
            return std::nullopt;

        return Placed{ target->Into, target->Parent, target->Into ? -1 : target->After, target->Depth };
    }

    Placed Into(int parent, int depth) { return { true, parent, -1, depth }; }
    Placed First(int parent, int depth) { return { false, parent, -1, depth }; }
    Placed After(int after, int parent, int depth) { return { false, parent, after, depth }; }
}

TEST_CASE("A third of a row at each edge puts what is dragged between it and its neighbor", "[hierarchy drop]")
{
    const std::vector<Row> rows = Tree();

    CHECK(Of(At(rows, kFloor, 7.0f)) == First(kRoot, 1));
    CHECK(Of(At(rows, kFloor, 9.0f)) == Into(kFloor, 2));
    CHECK(Of(At(rows, kFloor, 15.0f)) == Into(kFloor, 2));
    CHECK(Of(At(rows, kFloor, 17.0f)) == After(kFloor, kRoot, 1));

    SECTION("Nothing goes beside the root")
    {
        CHECK(Of(At(rows, kRoot, 1.0f)) == Into(kRoot, 1));
        CHECK(Of(At(rows, kRoot, 23.0f)) == Into(kRoot, 1));
    }

    SECTION("A row that takes nothing is split in halves")
    {
        std::vector<Row> instanced = Tree();
        instanced[kFloor].Takes = false;

        CHECK(Of(At(instanced, kFloor, 11.0f)) == First(kRoot, 1));
        CHECK(Of(At(instanced, kFloor, 13.0f)) == After(kFloor, kRoot, 1));
    }

    SECTION("A zone is left only well past its edge")
    {
        Hover hover;
        const auto at = [&](float within) { return Of(hierarchy_drop::Choose(rows, { .Y = kRow + within, .RowHeight = kRow }, hover)); };

        CHECK(at(12.0f) == Into(kFloor, 2));
        CHECK(at(6.0f) == Into(kFloor, 2));
        CHECK(at(4.0f) == First(kRoot, 1));
        CHECK(at(9.0f) == First(kRoot, 1));
        CHECK(at(12.0f) == Into(kFloor, 2));
    }
}

TEST_CASE("The line's level goes from the row below it to the row above it", "[hierarchy drop]")
{
    const std::vector<Row> rows = Tree();

    SECTION("Between two of a group there is one")
    {
        for (int depth = 0; depth < 4; ++depth)
            CHECK(Of(At(rows, kSun, 23.0f, depth)) == After(kSun, kLights, 2));
    }

    SECTION("Below an open row only its first child is possible")
    {
        for (int depth = 0; depth < 4; ++depth)
            CHECK(Of(At(rows, kLights, 23.0f, depth)) == First(kLights, 2));
    }

    SECTION("Above an open row's first child too")
    {
        CHECK(Of(At(rows, kSun, 1.0f, 1)) == First(kLights, 2));
    }

    SECTION("At the end of a group each level of the rows above can be chosen")
    {
        for (const auto at : { At(rows, kBlueChild, 23.0f, 1), At(rows, kCamera, 1.0f, 1) })
            CHECK(Of(at) == After(kLights, kRoot, 1));

        CHECK(Of(At(rows, kBlueChild, 23.0f, 2)) == After(kBlue, kLights, 2));
        CHECK(Of(At(rows, kBlueChild, 23.0f, 3)) == After(kBlueChild, kBlue, 3));
        CHECK(Of(At(rows, kBlueChild, 23.0f, 9)) == After(kBlueChild, kBlue, 3));
        CHECK(Of(At(rows, kBlueChild, 23.0f, -3)) == After(kLights, kRoot, 1));
    }

    SECTION("Below the last row it is the line under that row, never deeper than it")
    {
        CHECK(Of(At(rows, 7, 40.0f, 1)) == After(kCamera, kRoot, 1));
        CHECK(Of(At(rows, 9, 0.0f, 3)) == After(kCamera, kRoot, 1));
        CHECK(At(rows, 7, 0.0f, 1)->Line == 7);
    }

    SECTION("A root that shows nothing takes the first child")
    {
        CHECK(Of(At({ { .Depth = 0 } }, 3, 0.0f)) == First(kRoot, 1));
    }
}

TEST_CASE("What is dragged can't go into itself", "[hierarchy drop]")
{
    SECTION("Neither onto what is under it nor between that")
    {
        const std::vector<Row> rows = Dragging(kLights);

        CHECK_FALSE(At(rows, kSun, 12.0f));
        CHECK_FALSE(At(rows, kSun, 23.0f));
        CHECK_FALSE(At(rows, kBlue, 1.0f));
        CHECK_FALSE(At(rows, kBlueChild, 12.0f));
    }

    SECTION("Below it, it is no deeper than it is")
    {
        const std::vector<Row> rows = Dragging(kLights);

        CHECK(Of(At(rows, kCamera, 1.0f, 3)) == After(kLights, kRoot, 1));
    }

    SECTION("On its own row it stays where it is, until it is moved sideways")
    {
        const std::vector<Row> rows = Dragging(kCamera);

        CHECK(Of(At(rows, kCamera, 12.0f, 1)) == After(kLights, kRoot, 1));
        CHECK(Of(At(rows, kCamera, 12.0f, 2)) == After(kBlue, kLights, 2)); // into the group above
    }

    SECTION("Moved left on its own row, the last of a group goes out of it")
    {
        const std::vector<Row> rows = Dragging(kBlue);

        CHECK(Of(At(rows, kBlue, 4.0f, 2)) == After(kSun, kLights, 2));
        CHECK(Of(At(rows, kBlue, 12.0f, 1)) == After(kLights, kRoot, 1));
        CHECK(At(rows, kBlue, 12.0f, 1)->Line == kCamera);
    }

    SECTION("On the line at its bottom the levels go out from its own")
    {
        const std::vector<Row> rows = Dragging(kBlue);

        CHECK(Of(At(rows, kBlueChild, 23.0f, 2)) == After(kBlue, kLights, 2)); // the line under what is dragged
        CHECK(Of(At(rows, kCamera, 1.0f, 3)) == After(kBlue, kLights, 2));
        CHECK(Of(At(rows, kCamera, 1.0f, 1)) == After(kLights, kRoot, 1));
    }
}

TEST_CASE("Nothing goes into what takes no children, such as an instance's contents", "[hierarchy drop]")
{
    // Camera is an instance here, with read-only contents shown under it
    std::vector<Row> rows = Tree();
    rows[kCamera].Holds = rows[kCamera].Takes = false;
    rows.push_back({ .Depth = 2, .Holds = false, .Takes = false });
    rows.push_back({ .Depth = 2, .Holds = false, .Takes = false });

    CHECK_FALSE(At(rows, kCamera, 20.0f)); // first child of the instance
    CHECK_FALSE(At(rows, 7, 20.0f));       // between its contents

    // Below its contents the line snaps out of it
    CHECK(Of(At(rows, 8, 20.0f, 2)) == After(kCamera, kRoot, 1));
}

TEST_CASE("What is only given to an entity goes onto a row", "[hierarchy drop]")
{
    std::vector<Row> rows = Tree();
    rows[kSun].Takes = false;

    CHECK(Of(At(rows, kFloor, 1.0f, 1, false)) == Into(kFloor, 2));
    CHECK(Of(At(rows, kFloor, 23.0f, 1, false)) == Into(kFloor, 2));
    CHECK_FALSE(At(rows, kSun, 12.0f, 1, false));
    CHECK_FALSE(At(rows, 9, 0.0f, 1, false));
}

TEST_CASE("A level is moved for each indent sideways, from two thirds of one", "[hierarchy drop]")
{
    using hierarchy_drop::LevelsMoved;

    CHECK(LevelsMoved(0.0f, 18.0f) == 0);
    CHECK(LevelsMoved(11.0f, 18.0f) == 0);
    CHECK(LevelsMoved(12.0f, 18.0f) == 1);
    CHECK(LevelsMoved(29.0f, 18.0f) == 1);
    CHECK(LevelsMoved(30.0f, 18.0f) == 2);
    CHECK(LevelsMoved(-11.0f, 18.0f) == 0);
    CHECK(LevelsMoved(-13.0f, 18.0f) == -1);
}
