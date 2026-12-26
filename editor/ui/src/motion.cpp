#include "motion.hpp"

#include <algorithm>
#include <cmath>

#include <imgui_internal.h>

namespace crimson::editor::ui::motion
{
    static bool s_byKeyboard = false;

    void NewFrame()
    {
        if (ImGui::IsAnyMouseDown())
        {
            s_byKeyboard = false;
            return;
        }

        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
        {
            const ImGuiKey named = static_cast<ImGuiKey>(key);

            if (!ImGui::IsMouseKey(named) && ImGui::IsKeyPressed(named, false))
                s_byKeyboard = true;
        }
    }

    float Progress(float elapsed, float seconds)
    {
        if (s_byKeyboard)
            return 1.0f;

        const float left = 1.0f - std::clamp(elapsed / seconds, 0.0f, 1.0f);
        return 1.0f - left * left * left * left;
    }

    float Appearance(float seconds)
    {
        ImGuiStorage& storage = *ImGui::GetStateStorage();
        const ImGuiID id = ImHashStr("Appearance");

        const float elapsed = ImGui::IsWindowAppearing() ? 0.0f : storage.GetFloat(id) + ImGui::GetIO().DeltaTime;
        storage.SetFloat(id, elapsed);

        return Progress(elapsed, seconds);
    }

    float Slide(ImGuiStorage& storage, ImGuiID id, float target, float seconds)
    {
        const ImGuiID fromId = ImHashStr("From", 0, id);
        const ImGuiID toId = ImHashStr("To", 0, id);
        const ImGuiID elapsedId = ImHashStr("Elapsed", 0, id);

        float from = storage.GetFloat(fromId, target);
        float to = storage.GetFloat(toId, target);
        float elapsed = storage.GetFloat(elapsedId, seconds) + ImGui::GetIO().DeltaTime;

        // A new target starts from wherever the value has got to
        if (to != target)
        {
            from = std::lerp(from, to, Progress(elapsed, seconds));
            to = target;
            elapsed = 0.0f;
        }

        storage.SetFloat(fromId, from);
        storage.SetFloat(toId, to);
        storage.SetFloat(elapsedId, elapsed);

        return std::lerp(from, to, Progress(elapsed, seconds));
    }
}
