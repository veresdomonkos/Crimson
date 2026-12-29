#pragma once
#include <glm/glm.hpp>

namespace crimson
{
    // What a view is drawn with: the editor camera's, or a scene camera's
    struct CameraView
    {
        glm::mat4 View{1.0f};
        glm::mat4 Projection{1.0f};
        glm::vec3 Position{0.0f};

        [[nodiscard]] glm::mat4 GetViewProj() const { return Projection * View; }
    };
}
