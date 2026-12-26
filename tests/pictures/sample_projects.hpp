#pragma once
#include <filesystem>

namespace crimson::pictures
{
    // The projects the scenarios show
    enum class Sample
    {
        Docs,   // a copy of the project that SetDocsProject names, for the documentation's screenshots
        Mockup, // with the names and the places of the approved mockup, for laying a picture beside the mockup's
        Models  // made of a .glb with sub-assets, the engine's meshes and a material, with references that are empty and missing
    };

    void SetDocsProject(const std::filesystem::path& project);

    // Makes the project anew in a folder of its name under parent, and returns that folder
    [[nodiscard]] std::filesystem::path MakeProject(Sample sample, const std::filesystem::path& parent);
}
