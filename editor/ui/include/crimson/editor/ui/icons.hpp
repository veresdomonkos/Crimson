#pragma once
#include <string_view>

// Icons from the Lucide font (editor/ui/resources/fonts/lucide.ttf, version 1.61.0), merged into the editor's fonts, so they
// can go straight into a label: ui::Button(icons::kMove). Only the icons the editor uses are here. To add one, find its
// codepoint in the codepoints.json of the same Lucide release, and write it as UTF-8.

namespace crimson::editor::ui::icons
{
    inline constexpr const char* kFolder = "\xEE\x83\x97"; // folder, U+E0D7
    inline constexpr const char* kFolderOpen = "\xEE\x89\x87"; // folder-open, U+E247
    inline constexpr const char* kMesh = "\xEE\x81\xA1"; // box, U+E061
    inline constexpr const char* kMaterial = "\xEE\x87\x9D"; // palette, U+E1DD
    inline constexpr const char* kShader = "\xEE\x83\x83"; // file-code, U+E0C3
    inline constexpr const char* kTexture = "\xEE\x83\xB6"; // image, U+E0F6
    inline constexpr const char* kScene = "\xEE\x8A\x9B"; // clapperboard, U+E29B
    inline constexpr const char* kFile = "\xEE\x83\x80"; // file, U+E0C0
    inline constexpr const char* kEntity = "\xEE\x92\xB0"; // circle-dashed, U+E4B0
    inline constexpr const char* kDirectionalLight = "\xEE\x85\xB8"; // sun, U+E178
    inline constexpr const char* kPointLight = "\xEE\x87\x82"; // lightbulb, U+E1C2
    inline constexpr const char* kSpotLight = "\xEE\x94\xA3"; // cone, U+E523
    inline constexpr const char* kCamera = "\xEE\x86\xA5"; // video, U+E1A5
    inline constexpr const char* kCollider = "\xEE\x87\x8B"; // box-select, U+E1CB
    inline constexpr const char* kTrigger = "\xEE\x89\x97"; // scan, U+E257
    inline constexpr const char* kRigidBody = "\xEE\x94\xB0"; // weight, U+E530
    inline constexpr const char* kPhysicsMaterial = "\xEE\x8E\xB9"; // footprints, U+E3B9
    inline constexpr const char* kSceneInstance = "\xEE\x84\xA9"; // package, U+E129
    inline constexpr const char* kClear = "\xEE\x81\x91"; // ban, U+E051
    inline constexpr const char* kGroupRepeats = "\xEE\x94\xA9"; // layers-3, U+E529
    inline constexpr const char* kMove = "\xEE\x84\xA1"; // move, U+E121
    inline constexpr const char* kRotate = "\xEE\x8B\xAA"; // rotate-3d, U+E2EA
    inline constexpr const char* kScale = "\xEE\x8B\xAC"; // scaling, U+E2EC
    inline constexpr const char* kEditShape = "\xEE\x99\xBC"; // vector-square, U+E67C
    inline constexpr const char* kLocalSpace = "\xEE\x8B\xBE"; // axis-3d, U+E2FE
    inline constexpr const char* kWorldSpace = "\xEE\x83\xA8"; // globe, U+E0E8
    inline constexpr const char* kTransform = "\xEE\x8B\xA5"; // move-3d, U+E2E5
    inline constexpr const char* kSearch = "\xEE\x85\x91"; // search, U+E151
    inline constexpr const char* kError = "\xEE\x81\xB7"; // circle-alert, U+E077
    inline constexpr const char* kWarning = "\xEE\x86\x93"; // triangle-alert, U+E193
    inline constexpr const char* kSuccess = "\xEE\x88\xA6"; // circle-check, U+E226
    inline constexpr const char* kInfo = "\xEE\x83\xB9"; // info, U+E0F9
    inline constexpr const char* kPicker = "\xEE\x8D\x85"; // circle-dot, U+E345
    inline constexpr const char* kChevronLeft = "\xEE\x81\xAE"; // chevron-left, U+E06E
    inline constexpr const char* kChevronRight = "\xEE\x81\xAF"; // chevron-right, U+E06F
    inline constexpr const char* kChevronDown = "\xEE\x81\xAD"; // chevron-down, U+E06D
    inline constexpr const char* kPlay = "\xEE\x84\xBC"; // play, U+E13C
    inline constexpr const char* kFill = "\xEE\x84\x92"; // maximize-2, U+E112
    inline constexpr const char* kRestore = "\xEE\x84\x9B"; // minimize-2, U+E11B
    inline constexpr const char* kPause = "\xEE\x84\xAE"; // pause, U+E12E
    inline constexpr const char* kStep = "\xEE\x8F\xAA"; // step-forward, U+E3EA
    inline constexpr const char* kStop = "\xEE\x85\xA7"; // square, U+E167
    inline constexpr const char* kRemove = "\xEE\x86\xB2"; // x, U+E1B2
    inline constexpr const char* kTick = "\xEE\x81\xAC"; // check, U+E06C

    inline constexpr const char* kAdd = "\xEE\x84\xBD"; // plus, U+E13D
    inline constexpr const char* kGrip = "\xEE\x83\xAB"; // grip-vertical, U+E0EB

    inline constexpr const char* kScript = kShader; // a component of the project's own, without an icon

    // An icon by its Lucide name, which is how a component registers its own. Null for a name that isn't here.
    inline const char* Named(std::string_view name)
    {
        struct Entry
        {
            std::string_view Name;
            const char* Icon;
        };

        static constexpr Entry kEntries[] = {
            { "folder", kFolder }, { "folder-open", kFolderOpen }, { "box", kMesh }, { "palette", kMaterial },
            { "file-code", kShader }, { "image", kTexture }, { "clapperboard", kScene }, { "file", kFile },
            { "circle-dashed", kEntity }, { "sun", kDirectionalLight }, { "lightbulb", kPointLight },
            { "cone", kSpotLight }, { "video", kCamera }, { "box-select", kCollider }, { "scan", kTrigger }, { "weight", kRigidBody },
            { "footprints", kPhysicsMaterial }, { "ban", kClear }, { "layers-3", kGroupRepeats }, { "package", kSceneInstance }, { "move", kMove }, { "rotate-3d", kRotate },
            { "scaling", kScale }, { "vector-square", kEditShape }, { "axis-3d", kLocalSpace }, { "globe", kWorldSpace }, { "move-3d", kTransform },
            { "search", kSearch }, { "circle-alert", kError }, { "triangle-alert", kWarning },
            { "circle-check", kSuccess }, { "info", kInfo }, { "circle-dot", kPicker }, { "chevron-right", kChevronRight }, { "chevron-left", kChevronLeft },
            { "chevron-down", kChevronDown }, { "play", kPlay }, { "pause", kPause }, { "step-forward", kStep }, { "square", kStop },
            { "x", kRemove }, { "check", kTick }, { "plus", kAdd }, { "grip-vertical", kGrip },
        };

        for (const Entry& entry : kEntries)
        {
            if (entry.Name == name)
                return entry.Icon;
        }

        return nullptr;
    }
}
