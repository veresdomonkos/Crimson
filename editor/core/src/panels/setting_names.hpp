#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace crimson::editor
{
    // The names of what the project defines: action maps, actions and collision layers

    template <typename T>
    [[nodiscard]] std::vector<std::string> NamesOf(const std::vector<T>& list)
    {
        std::vector<std::string> names;
        for (const T& entry : list)
            names.push_back(entry.Name);

        return names;
    }

    // "Jump", or "Jump2" if there is one already
    [[nodiscard]] std::string FreeName(std::string_view wanted, const std::vector<std::string>& names);

    // What is wrong with a name, or empty. The names are all of its list, with itself. Scripts get a constant of the name.
    [[nodiscard]] std::string NameProblem(std::string_view name, const std::vector<std::string>& names);

    // Whether every name in the list is
    template <typename T>
    [[nodiscard]] bool AreNamesFine(const std::vector<T>& list)
    {
        const std::vector<std::string> names = NamesOf(list);
        return std::ranges::all_of(names, [&](const std::string& name) { return NameProblem(name, names).empty(); });
    }

    // A row under the one it is about
    void DrawWarning(std::string_view text);

    struct NameRow
    {
        const char* Label = "Name";
        std::string_view Unsaved; // what isn't saved while the name can't be
        bool CanRemove = true;
    };

    // A name, and what deletes the thing it is the name of. Returns whether the name changed.
    bool DrawName(std::string& name, const std::vector<std::string>& names, const NameRow& row, bool& remove);
}
