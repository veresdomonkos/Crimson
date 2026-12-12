#pragma once
#include <string>
#include <vector>

#include "crimson/renderer/mesh.hpp"
#include "crimson/renderer/resource_handles.hpp"

namespace crimson
{
    // A mesh as the renderer draws it: its vertices and indices in GPU buffers, and what its sub meshes are made of
    struct GpuMesh
    {
        VertexBufferHandle VertexBuffer;
        IndexBufferHandle  IndexBuffer;

        std::vector<SubMesh> SubMeshes;
        std::vector<std::string> MaterialSlots; // one name per material slot, which SubMesh::MaterialSlot and a renderer's MaterialAssets index
        MeshBounds Bounds;
    };
}
