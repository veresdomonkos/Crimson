#include "crimson_editor/panels/shader_sections.hpp"

#include <string>

#include "crimson_editor/ui/property_fields.hpp"

namespace crimson::editor
{
    bool ShaderPropertiesSection::Visible(const AssetDraw<Shader>& draw) const
    {
        return draw.Asset && !draw.Asset->Interface.Properties.empty();
    }

    bool ShaderPropertiesSection::Draw(AssetDraw<Shader>& draw)
    {
        if (!ui::props::BeginTable("##ShaderProperties"))
            return false;

        const std::vector<const ShaderPropertyInfo*> properties = SortedByName(draw.Asset->Interface.Properties);

        if (const ui::props::List list("Properties", properties.size()); list)
        {
            for (const ShaderPropertyInfo* property : properties)
                ui::props::Text(property->Name.c_str(), std::to_string(property->Size) + " bytes");
        }

        ui::props::EndTable();
        return false;
    }

    bool ShaderTexturesSection::Visible(const AssetDraw<Shader>& draw) const
    {
        return draw.Asset && !draw.Asset->Interface.Textures.empty();
    }

    bool ShaderTexturesSection::Draw(AssetDraw<Shader>& draw)
    {
        if (!ui::props::BeginTable("##ShaderTextures"))
            return false;

        const std::vector<const ShaderMaterialTexture*> textures = SortedByName(draw.Asset->Interface.Textures);

        if (const ui::props::List list("Textures", textures.size()); list)
        {
            for (const ShaderMaterialTexture* texture : textures)
                ui::props::Text(texture->Name.c_str(), "Binding " + std::to_string(texture->Binding));
        }

        ui::props::EndTable();
        return false;
    }
}
