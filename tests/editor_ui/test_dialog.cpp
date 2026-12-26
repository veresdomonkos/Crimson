#include <catch2/catch_test_macros.hpp>

#include <optional>

#include <imgui.h>

#include "crimson/editor/ui/dialog.hpp"

#include "support/imgui_context.hpp"

namespace ui = crimson::editor::ui;

namespace
{
    // What the dialog with these buttons answers once the key is pressed, with a problem with its name or without
    std::optional<ui::DialogRole> Answer(ImGuiKey key, std::initializer_list<ui::DialogButton> buttons, const char* problem = "")
    {
        const crimson::tests::ImGuiContextGuard context;
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(800.0f, 600.0f);
        io.DeltaTime = 1.0f / 60.0f;

        std::optional<ui::DialogRole> answer;
        std::string name = "bunny";
        const auto frame = [&]
        {
            ImGui::NewFrame();
            ImGui::Begin("Rig");
            {
                ui::Dialog dialog("Rename", "Test", [] { return true; });
                if (dialog)
                {
                    dialog.Name(name, problem);

                    if (const std::optional<ui::DialogRole> pressed = dialog.Buttons(buttons))
                        answer = pressed;
                }
            }
            ImGui::End();
            ImGui::EndFrame();
        };

        for (int i = 0; i < 3; ++i)
            frame();

        io.AddKeyEvent(key, true);
        frame();
        io.AddKeyEvent(key, false);
        frame();
        return answer;
    }
}

TEST_CASE("Enter presses only a dialog's main button, and Escape only its Cancel", "[dialog]")
{
    const ui::DialogButton main{ "Rename" };
    const ui::DialogButton remove{ "Delete", ui::DialogRole::Delete };
    const ui::DialogButton discard{ "Discard", ui::DialogRole::Discard };
    const ui::DialogButton cancel{ "Cancel", ui::DialogRole::Cancel };

    CHECK(Answer(ImGuiKey_Enter, { main, cancel }) == ui::DialogRole::Main);
    CHECK(Answer(ImGuiKey_Enter, { remove, cancel }) == std::nullopt);
    CHECK(Answer(ImGuiKey_Escape, { remove, cancel }) == ui::DialogRole::Cancel);
    CHECK(Answer(ImGuiKey_Escape, { main, discard }) == std::nullopt);

    // Not while the name can't be
    CHECK(Answer(ImGuiKey_Enter, { main, cancel }, "It has no name") == std::nullopt);
}
