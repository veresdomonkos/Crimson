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

    // A line in a box under the one of the name, saying what is wrong with it and what isn't saved until it is changed
    void DrawNameProblem(std::string_view name, const std::vector<std::string>& names, std::string_view unsaved);
}
