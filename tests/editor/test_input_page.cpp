#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include <crimson/editor/panels/input_page.hpp>

using namespace crimson;
using namespace crimson::editor;

TEST_CASE("A control that two bindings of a map have is told", "[input page]")
{
    InputActions actions = input_actions::Starter();
    CHECK(input_page::UsedTwice(actions.Maps[0]).empty());

    actions.Maps[0].Actions[3].KeyboardMouse = { { KeyPosition::Space } };
    CHECK(input_page::UsedTwice(actions.Maps[0]) == std::vector<InputControl>{ KeyPosition::Space });
}

TEST_CASE("The name of an action is one that a script can have", "[input page]")
{
    const std::vector<std::string> names = { "Jump", "Grab", "Grab", "Look_2" };

    CHECK(input_page::NameProblem("Jump", names).empty());
    CHECK(input_page::NameProblem("Look_2", names).empty());

    for (const char* name : { "", "Grab", "Pick Up", "2nd", "Ugr\xC3\xA1s" })
    {
        CAPTURE(name);
        CHECK_FALSE(input_page::NameProblem(name, names).empty());
    }

    // Two maps can have an action of the same name
    InputActions actions = input_actions::Starter();
    actions.Maps.push_back({ .Id = { AssetID::Generate() }, .Name = "Menu", .Actions = { { .Id = ActionID::Generate(), .Name = "Jump" } } });
    CHECK(input_page::NamesAreFine(actions));

    actions.Maps[1].Name = "Gameplay";
    CHECK_FALSE(input_page::NamesAreFine(actions));
}
