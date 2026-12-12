#pragma once
#include <string_view>

#include <glm/vec3.hpp>

#include <crimson/asset_manager/assets/scene.hpp>

#include "crimson_editor/panels/asset_type_registry.hpp"

namespace crimson::editor
{
    // Makes an instance of the scene in the open one, at the position, and selects it
    void InstantiateScene(EditorContext& context, AssetID scene, const glm::vec3& position);

    // What a scene asset says in the Inspector. Its settings are edited on the open scene, in Scene Settings, so there is
    // nothing to change here.
    class SceneHintSection final : public AssetSection<Scene>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Scene"; }
        [[nodiscard]] bool Visible(const AssetDraw<Scene>&) const override { return true; }
        [[nodiscard]] bool EditsAsset() const override { return false; }
        bool Draw(AssetDraw<Scene>& draw) override;
    };
}
