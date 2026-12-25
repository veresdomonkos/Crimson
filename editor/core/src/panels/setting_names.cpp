#include "setting_names.hpp"

#include <format>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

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

    void DrawWarning(std::string_view text)
    {
        ui::props::BeginRow("");
        ui::WrappedText(text, ui::theme::Warning);
        ui::props::EndRow(false);
    }

    bool DrawName(std::string& name, const std::vector<std::string>& names, const NameRow& row, bool& remove)
    {
        bool changed = false;

        ui::props::BeginRow(row.Label);
        {
            const ui::Row line;
            ui::NextItemFills(ui::ButtonWidth("Delete") + ui::ItemSpacing().x);
            changed = ui::InputText("##Name", name);

            const ui::Disabled disabled(!row.CanRemove);
            remove = ui::Button("Delete");
        }
        ui::props::EndRow(false);

        if (const std::string problem = NameProblem(name, names); !problem.empty())
            DrawWarning(std::format("{}. {} aren't saved until this is changed.", problem, row.Unsaved));

        return changed;
    }
}
