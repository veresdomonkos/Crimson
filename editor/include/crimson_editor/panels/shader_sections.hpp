#pragma once
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

#include <crimson/asset_manager/assets/shader.hpp>

#include "crimson_editor/panels/asset_type_registry.hpp"

namespace crimson::editor
{
    // What a shader's interface names, in the order of their names
    template <typename T>
    [[nodiscard]] std::vector<const T*> SortedByName(const std::unordered_map<PropertyId, T, PropertyIdHash>& map)
    {
        std::vector<const T*> items;
        items.reserve(map.size());

        for (const auto& [id, item] : map)
            items.push_back(&item);

        std::ranges::sort(items, {}, [](const T* item) { return item->Name; });
        return items;
    }

    // The properties a shader's materials can set, and how big each is
    class ShaderPropertiesSection final : public AssetSection<Shader>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Properties"; }
        [[nodiscard]] bool Visible(const AssetDraw<Shader>& draw) const override;
        bool Draw(AssetDraw<Shader>& draw) override;
    };

    // The textures a shader's materials can set, and where each is bound
    class ShaderTexturesSection final : public AssetSection<Shader>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Textures"; }
        [[nodiscard]] bool Visible(const AssetDraw<Shader>& draw) const override;
        bool Draw(AssetDraw<Shader>& draw) override;
    };
}
