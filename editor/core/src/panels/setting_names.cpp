#include "setting_names.hpp"

#include <format>

#include "crimson/editor/ui/pages.hpp"

namespace crimson::editor
{
    std::string FreeName(std::string_view wanted, const std::vector<std::string>& names)
    {
        std::string name(wanted);
        for (int number = 2; std::ranges::contains(names, name); ++number)
            name = std::format("{}{}", wanted, number);

        return name;
    }

    std::string NameProblem(std::string_view name, const std::vector<std::string>& names)
    {
        if (name.empty())
            return "It has no name";

        const auto isDigit = [](unsigned char letter) { return letter >= '0' && letter <= '9'; };
        const auto isAllowed = [&](unsigned char letter)
        {
            return isDigit(letter) || letter == '_' || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z');
        };

        if (!std::ranges::all_of(name, isAllowed) || isDigit(static_cast<unsigned char>(name.front())))
            return "A name has only letters, digits and _, and doesn't start with a digit";

        if (std::ranges::count(names, name) > 1)
            return "Another one has this name";

        return {};
    }

    void DrawNameProblem(std::string_view name, const std::vector<std::string>& names, std::string_view unsaved)
    {
        const std::string problem = NameProblem(name, names);
        if (problem.empty())
            return;

        const ui::page::Line line("##Problem", { .Height = 28.0f, .Rule = false });
        line.At(12.0f, 20.0f);
        ui::page::Warning(std::format("{}. {} aren't saved until this is changed.", problem, unsaved));
    }
}
