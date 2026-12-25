#pragma once
#include <filesystem>

namespace crimson::pictures
{
    // The projects the scenarios show
    enum class Sample
    {
        Demo,   // a copy of samples/Demo
        Models  // made of a .glb with sub-assets, the engine's meshes and a material, with references that are empty and missing
    };

    // Makes the project anew in a folder of its name under parent, and returns that folder
    [[nodiscard]] std::filesystem::path MakeProject(Sample sample, const std::filesystem::path& parent);
}
