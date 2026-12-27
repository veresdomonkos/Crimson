#pragma once
#include <optional>

#include <glm/glm.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor
{
    // Cuts a line in clip space to what is past the near plane, which is 0 in depth. False if nothing is left.
    inline bool ClipToNear(glm::vec4& from, glm::vec4& to)
    {
        if (from.z < 0.0f && to.z < 0.0f)
            return false;

        if (from.z < 0.0f)
            from = glm::mix(from, to, from.z / (from.z - to.z));
        else if (to.z < 0.0f)
            to = glm::mix(to, from, to.z / (to.z - from.z));

        return from.w > 0.0f && to.w > 0.0f;
    }

    // Where a point in clip space is in the rect the picture is shown in, whose top is the top of clip space
    inline glm::vec2 ToScreen(const glm::vec4& clip, const ui::Rect& picture)
    {
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        return picture.Min + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * picture.Size();
    }

    // Nothing for a point before the near plane
    inline std::optional<glm::vec2> Project(const glm::vec3& point, const glm::mat4& viewProj, const ui::Rect& picture)
    {
        const glm::vec4 clip = viewProj * glm::vec4(point, 1.0f);
        if (clip.z < 0.0f || clip.w <= 0.0f)
            return std::nullopt;

        return ToScreen(clip, picture);
    }
}
