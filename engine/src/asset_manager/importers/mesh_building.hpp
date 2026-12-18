#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "crimson/asset_manager/assets/mesh.hpp"
#include "asset_manager/binary_io.hpp"

namespace crimson
{
    // A mesh from the corners of its triangles, three per triangle with their tangents already in. Corners that came out the
    // same are one vertex, and ones that only differ in their tangent, at a seam where the UVs are mirrored, stay apart. The
    // indices are grouped into a SubMesh per slot, in slot order, and a slot no triangle uses has none. A triangle's slot is
    // an index of the slots, and the bounds are the vertices'.
    [[nodiscard]] Mesh WeldTriangles(std::span<const MeshVertex> corners, std::span<const uint32_t> triangleSlots, std::vector<std::string> slots);

    // The geometry and the material slots of a mesh as bytes and back, for what an import keeps. False for bytes that aren't
    // what AppendGeometry made.
    void AppendGeometry(std::string& bytes, const Mesh& mesh);
    [[nodiscard]] bool ReadGeometry(Reader& reader, Mesh& mesh);
}
