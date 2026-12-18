#include <algorithm>
#include <string>
#include <vector>

#include <crimson/asset_manager/assets/shader.hpp>

#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/property_fields.hpp"
#include "crimson_editor/ui/widgets.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    namespace
    {
        template <typename T>
        std::vector<const T*> SortedByName(const std::unordered_map<PropertyId, T, PropertyIdHash>& map)
        {
            std::vector<const T*> items;
            items.reserve(map.size());

            for (const auto& [id, item] : map)
                items.push_back(&item);

            std::ranges::sort(items, {}, [](const T* item) { return item->Name; });
            return items;
        }

        // What its materials can set, which can be looked at
        class ShaderAddon final : public InspectorAddon
        {
        public:
            void Sections(SectionList& sections, InspectorDraw& draw) override
            {
                const AssetManager& assets = draw.Editor.Session.GetAssets();
                const Shader* shader = assets.Find(assets.Database().As<Shader>(draw.Asset->Id));
                if (!shader)
                    return;

                const ShaderInterface& shaderInterface = shader->Interface;

                if (!shaderInterface.Properties.empty())
                {
                    sections.Add("Properties", false, [&shaderInterface]
                    {
                        if (!ui::props::BeginTable("##ShaderProperties"))
                            return;

                        for (const ShaderPropertyInfo* property : SortedByName(shaderInterface.Properties))
                            ui::props::Text(property->Name.c_str(), (std::to_string(property->Size) + " bytes").c_str());

                        ui::props::EndTable();
                    });
                }

                if (!shaderInterface.Textures.empty())
                {
                    sections.Add("Textures", false, [&shaderInterface]
                    {
                        if (!ui::props::BeginTable("##ShaderTextures"))
                            return;

                        for (const ShaderMaterialTexture* texture : SortedByName(shaderInterface.Textures))
                            ui::props::Text(texture->Name.c_str(), "");

                        ui::props::EndTable();
                    });
                }
            }
        };

        class ShaderPlugin final : public TypePlugin
        {
        public:
            bool Handles(const TypeRegistration& type) const override { return type.Key.Is<Shader>(); }
            std::unique_ptr<InspectorAddon> MakeAddon() const override { return std::make_unique<ShaderAddon>(); }

            bool HasOpen() const override { return true; }

            bool CanOpen(const AssetInfo& asset, EditorContext& editor) const override
            {
                return !editor.Session.GetAssets().Database().GetFilePath(asset.Id).empty();
            }

            // In the script editor from the preferences, or the program the system has for it
            void Open(const AssetInfo& asset, EditorContext& editor) const override
            {
                if (editor.OpenCodeFile)
                    editor.OpenCodeFile(editor.Session.GetAssets().Database().GetFilePath(asset.Id));
                else
                    OpenOutside(asset, editor);
            }
        };
    }

    std::unique_ptr<TypePlugin> MakeShaderPlugin()
    {
        return std::make_unique<ShaderPlugin>();
    }
}
