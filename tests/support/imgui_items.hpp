#pragma once
#include <algorithm>
#include <cstddef>
#include <format>
#include <stdexcept>
#include <string_view>

#include <imgui.h>
#include <imgui_internal.h>

// For what uses a real editor's UI by the names of its windows and items, rather than by places in them
namespace crimson::tests
{
    // The ids of the items of a panel, by the ids they are in, as ImGui makes them
    inline ImGuiID In(ImGuiID parent, std::string_view id) { return ImHashStr(id.data(), id.size(), parent); }
    inline ImGuiID In(ImGuiID parent, int id) { return ImHashData(&id, sizeof(id), parent); }

    inline ImGuiID In(ImGuiID parent, std::size_t hash)
    {
        const void* id = reinterpret_cast<const void*>(hash);
        return ImHashData(&id, sizeof(id), parent);
    }

    // The open window whose name has the text. Throws when there is none.
    inline ImGuiWindow& WindowNamed(std::string_view text)
    {
        const auto& windows = ImGui::GetCurrentContext()->Windows;
        const auto found = std::ranges::find_if(windows, [&](const ImGuiWindow* window) { return window->Active && std::string_view(window->Name).contains(text); });

        if (found == windows.end())
            throw std::runtime_error(std::format("There is no open window {}", text));

        return **found;
    }
}
