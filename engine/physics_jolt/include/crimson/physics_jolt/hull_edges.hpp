#pragma once
#include <vector>

#include <glm/glm.hpp>

#include "crimson/assets/mesh.hpp"

namespace crimson
{
    struct HullEdge
    {
        glm::vec3 From;
        glm::vec3 To;
    };

    // The edges of the convex hull that a mesh collider of a body that physics moves is, in the mesh's own space. None for a
    // mesh that no hull can be made of. For what draws it, such as the editor.
    [[nodiscard]] std::vector<HullEdge> HullEdgesOf(const Mesh& mesh);
}
