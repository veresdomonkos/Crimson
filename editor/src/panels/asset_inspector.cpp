#include "crimson_editor/panels/asset_inspector.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <crimson/core/file_read.hpp>

#include "crimson_editor/panels/asset_look.hpp"
#include "crimson_editor/panels/asset_field.hpp"
#include "crimson_editor/panels/component_fields.hpp"
#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/property_fields.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    // A section whose content is disabled, as a read-only asset's is, while the section itself can still be collapsed
    template <typename Draw>
    static void DisabledSection(const char* label, bool disabled, Draw&& draw)
    {
        const ui::Section section(label);
        if (!section)
            return;

        const ui::Disabled scope(disabled);
        draw();
    }

    // Whether a texture slot's name says it holds values rather than colors
    static bool HoldsData(const std::string& slot)
    {
        constexpr std::array kDataWords = { "Normal", "Metallic", "Roughness", "Occlusion", "Mask", "Height" };
        return std::ranges::any_of(kDataWords, [&](const char* word) { return slot.find(word) != std::string::npos; });
    }

    template <typename T>
    static std::vector<const T*> SortedByName(const std::unordered_map<PropertyId, T, PropertyIdHash>& map)
    {
        std::vector<const T*> items;
        items.reserve(map.size());

        for (const auto& [id, item] : map)
            items.push_back(&item);

        std::ranges::sort(items, {}, [](const T* item) { return item->Name; });
        return items;
    }

    static std::string FormatFileSize(std::uintmax_t bytes)
    {
        if (bytes < 1024)
            return std::to_string(bytes) + " B";

        if (bytes < 1024 * 1024)
            return std::to_string(bytes / 1024) + " KB";

        return std::to_string(bytes / (1024 * 1024)) + " MB";
    }

    bool PruneToShader(Material& data, const ShaderInterface& shader)
    {
        const std::size_t before = data.Properties.size() + data.Textures.size();

        std::erase_if(data.Properties, [&](const auto& item) { return !shader.Properties.contains(PropertyId(item.first)); });
        std::erase_if(data.Textures, [&](const auto& item) { return !shader.Textures.contains(PropertyId(item.first)); });

        return data.Properties.size() + data.Textures.size() != before;
    }

    // Prunes for the material's shader, if it loads
    static bool PruneToShader(const AssetManager& assets, Material& data)
    {
        const Shader* shader = assets.Find(data.Shader);
        return shader && PruneToShader(data, shader->Interface);
    }

    void AssetInspector::Draw(AssetID id)
    {
        const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(id);
        if (!info)
        {
            ui::Text("Nothing selected", ui::TextStyle::Muted);
            return;
        }

        DrawHeader(*info);

        // A material or scene is its own source, so only what is imported from a file has import settings, which its
        // drawing ends with
        if (info->Type.Is<Material>())          DrawMaterial(*info);
        else if (info->Type.Is<Texture>())      DrawTexture(*info);
        else if (info->Type.Is<Mesh>())         DrawMesh(*info);
        else if (info->Type.Is<Shader>())       DrawShader(*info);
        else if (info->Type.Is<Scene>())        DrawScene(*info);
    }

    void AssetInspector::DrawScene(const AssetInfo& info)
    {
        const SceneID scene = m_context.Session.GetAssets().Database().As<Scene>(info.Id);
        const bool open = scene == m_context.Session.GetSceneAsset();

        DisabledSection("Scene", false, [&]
        {
            {
                const ui::Disabled disabled(open);
                if (ui::Button(open ? "Open Already" : "Open", ui::ButtonSize::Fill))
                    m_context.Session.OpenScene(scene);
            }

            ui::Text("Drag it into the Scene view to use it in another scene", ui::TextStyle::Muted);
        });
    }

    void AssetInspector::DrawHeader(const AssetInfo& info)
    {
        const std::string name = std::filesystem::path(info.Path).filename().string();

        // The asset's icon in its type's color, as the Assets panel shows it, then its name
        {
            ui::Row row;
            ui::Text(AssetIcon(info.Type), AssetColor(info.Type));

            row.Gap(ui::InnerSpacing().x * 2.0f);
            const ui::BoldScope bold;
            ui::Text(m_context.Session.GetAssets().IsUnsaved(info.Id) ? name + " *" : name);
        }

        // What it is and where, in a smaller muted line
        {
            const ui::FontScope small(ui::theme::FontSmall);
            const std::string where = info.ReadOnly ? "engine, read-only" : info.Path;

            ui::WrappedText(std::string(info.Type.Name()) + "  \xC2\xB7  " + where, ui::theme::TextMuted);
        }

        ui::Spacing();
    }

    void AssetInspector::DrawMaterial(const AssetInfo& info)
    {
        AssetEdits& edits = m_context.Session.GetAssetEdits();
        const MaterialID id = m_context.Session.GetAssets().Database().As<Material>(info.Id);

        const Material* current = edits.Get(id);
        if (!current)
        {
            ui::Text("This material can't be read, see the console", ui::TextStyle::Muted);
            return;
        }

        Material data = *current;
        bool changed = false;

        DrawMaterialSettings(id, info.ReadOnly, data, changed);

        const Shader* shader = m_context.Session.GetAssets().Find(data.Shader);

        if (shader)
        {
            const ShaderInterface& shaderInterface = shader->Interface;

            if (!shaderInterface.Properties.empty())
                DisabledSection("Properties", info.ReadOnly, [&] { DrawMaterialProperties(shaderInterface, data, changed); });

            if (!shaderInterface.Textures.empty())
                DisabledSection("Textures", info.ReadOnly, [&] { DrawMaterialTextures(shaderInterface, data, changed); });
        }
        else
        {
            ui::Text("The shader can't be used, see the console", ui::TextStyle::Muted);
        }

        if (changed)
        {
            edits.Set(id, data);
            m_context.Session.MarkEdited(); // a drop or a choice from a list is a step right away, a drag only when it is let go
        }
    }

    void AssetInspector::DrawMaterialSettings(MaterialID id, bool readOnly, Material& data, bool& changed)
    {
        // Another material is drawn, so the picker was left by selecting it and the first one is still unpruned
        if (m_pickingShaderFor && m_pickingShaderFor != id)
        {
            if (const Material* left = m_context.Session.GetAssetEdits().Get(m_pickingShaderFor))
            {
                Material pruned = *left;
                if (PruneToShader(m_context.Session.GetAssets(), pruned))
                    m_context.Session.GetAssetEdits().Set(m_pickingShaderFor, pruned);
            }

            m_pickingShaderFor = {};
        }

        DisabledSection("Material", readOnly, [&] { DrawMaterialSettingsFields(data, changed); });

        // The picker closed, by Enter or a click outside, or by Escape and the old shader is back. Checked outside the
        // section, so closing it while picking doesn't leave the material unpruned.
        const bool picking = m_shaderField && m_context.Picker.IsOpenFor(m_shaderField);
        if (m_pickingShaderFor == id && !picking && PruneToShader(m_context.Session.GetAssets(), data))
            changed = true;

        m_pickingShaderFor = picking ? id : MaterialID{};
    }

    void AssetInspector::DrawMaterialSettingsFields(Material& data, bool& changed)
    {
        if (!ui::props::BeginTable("##MaterialSettings"))
            return;

        ui::props::BeginRow("Shader");

        ShaderID picked = data.Shader;
        m_shaderField = ui::IdOf("##Shader");

        if (AssetField<Shader>("##Shader", m_context, picked))
        {
            data.Shader = picked;
            changed = true;

            // To know what it has, for the properties and textures that go with it
            m_context.Session.GetAssets().Load(picked);

            // A drop has no picker to wait for
            if (!m_context.Picker.IsOpenFor(m_shaderField))
                PruneToShader(m_context.Session.GetAssets(), data);
        }

        ui::props::EndRow(false);

        static const MaterialSettings kDefaults;

        constexpr std::array kRenderModes = { "Opaque", "Transparent", "Cutout" };
        const int defaultRenderMode = static_cast<int>(kDefaults.RenderMode);
        int renderMode = static_cast<int>(data.Settings.RenderMode);

        if (ui::props::Combo("Render Mode", renderMode, kRenderModes.data(), static_cast<int>(kRenderModes.size()), &defaultRenderMode))
        {
            data.Settings.RenderMode = static_cast<MaterialRenderMode>(renderMode);
            changed = true;
        }

        constexpr std::array kCullModes = { "None", "Back", "Front" };
        const int defaultCull = static_cast<int>(kDefaults.Cull);
        int cull = static_cast<int>(data.Settings.Cull);

        if (ui::props::Combo("Cull", cull, kCullModes.data(), static_cast<int>(kCullModes.size()), &defaultCull))
        {
            data.Settings.Cull = static_cast<CullMode>(cull);
            changed = true;
        }

        ui::props::EndTable();
    }

    void AssetInspector::DrawMaterialProperties(const ShaderInterface& shader, Material& data, bool& changed)
    {
        // In the order the shader declares them
        std::vector<const ShaderPropertyInfo*> properties;
        properties.reserve(shader.Properties.size());

        for (const auto& [id, info] : shader.Properties)
            properties.push_back(&info);

        std::ranges::sort(properties, {}, [](const ShaderPropertyInfo* item) { return item->Offset; });

        if (!ui::props::BeginTable("##MaterialProperties"))
            return;

        for (const ShaderPropertyInfo* info : properties)
        {
            const ShaderPropertyInfo& property = *info;
            const std::string& name = property.Name;
            const std::size_t count = property.Size / sizeof(float);
            if (count < 1 || count > 4)
                continue;

            // What the shader starts the property at, which a reset goes back to
            std::array<float, 4> defaults{};
            std::copy_n(property.Default.begin(), std::min(count, property.Default.size()), defaults.begin());

            std::array<float, 4> values = defaults;
            if (const auto it = data.Properties.find(name); it != data.Properties.end())
                std::copy_n(it->second.Numbers.begin(), std::min(count, it->second.Numbers.size()), values.begin());

            const bool isColor = name.find("Color") != std::string::npos;
            const int channels = static_cast<int>(count);
            bool edited = false;

            if (count == 1)
            {
                edited = property.Range
                    ? ui::props::Slider(name.c_str(), values[0], property.Range->first, property.Range->second, &defaults[0])
                    : ui::props::Float(name.c_str(), values[0], 0.01f, 0.0f, 0.0f, &defaults[0]);
            }
            else if (isColor && count >= 3)
            {
                edited = ui::props::Color(name.c_str(), values.data(), channels, defaults.data());
            }
            else
            {
                // A range clamps every component to it
                const auto [min, max] = property.Range.value_or(std::pair{ 0.0f, 0.0f });
                edited = ui::props::Floats(name.c_str(), values.data(), channels, 0.01f, min, max, defaults.data());
            }

            if (!edited)
                continue;

            // A value back at the shader's default isn't the material's own anymore, so the file doesn't keep it
            if (std::equal(values.begin(), values.begin() + channels, defaults.begin()))
                data.Properties.erase(name);
            else
                data.Properties[name] = MaterialPropertyValue{ std::vector<float>(values.begin(), values.begin() + channels) };

            changed = true;
        }

        ui::props::EndTable();
    }

    void AssetInspector::DrawMaterialTextures(const ShaderInterface& shader, Material& data, bool& changed)
    {
        if (!ui::props::BeginTable("##MaterialTextures"))
            return;

        const AssetManager& assets = m_context.Session.GetAssets();

        for (const ShaderMaterialTexture* texture : SortedByName(shader.Textures))
        {
            const std::string& name = texture->Name;
            ui::props::BeginRow(name.c_str());

            const auto used = data.Textures.find(name);
            const TextureID current = used != data.Textures.end() ? used->second : TextureID{};
            const Texture* currentTexture = assets.Find(current);
            TextureID picked = current;

            ui::NextItemFills();
            AssetField<Texture>("##Texture", m_context, picked);

            ui::props::ResetTarget();

            if (currentTexture && HoldsData(name) && currentTexture->Settings.Srgb)
                ui::Text("This holds data, turn sRGB off on the texture", ui::theme::Warning);

            // Reset leaves the slot empty, for the shader's own default texture
            if (ui::props::EndRow(static_cast<bool>(current)))
                picked = {};

            if (picked != current)
            {
                if (picked)
                {
                    data.Textures[name] = picked;
                    m_context.Session.GetAssets().Load(picked);
                }
                else
                    data.Textures.erase(name);

                changed = true;
            }
        }

        ui::props::EndTable();
    }

    void AssetInspector::ShowTexture(const AssetInfo& info)
    {
        m_shownTexture = info.Id;
        m_textureSize.reset();
        m_textureFileSize = 0;

        const std::filesystem::path path = m_context.Session.GetAssets().Database().GetFilePath(info.Id);

        const std::optional<std::string> contents = ReadFile(path);
        if (!contents)
            return;

        m_textureFileSize = contents->size();
        m_textureSize = textures::ReadImageSize(std::as_bytes(std::span(*contents)));
    }

    void AssetInspector::DrawTexture(const AssetInfo& info)
    {
        if (m_shownTexture != info.Id)
            ShowTexture(info);

        const float available = ui::Available().x;
        const float aspect = m_textureSize && m_textureSize->second > 0
            ? static_cast<float>(m_textureSize->first) / static_cast<float>(m_textureSize->second)
            : 1.0f;

        if (const TextureHandle preview = m_context.Thumbnails.Get(m_context.Session.GetAssets().Database().As<Texture>(info.Id)))
            ui::Image(preview, glm::vec2(available, available / aspect));
        else
            ui::Text("This image can't be read, see the console", ui::TextStyle::Muted);

        ui::Spacing();

        DisabledSection("Details", false, [&]
        {
            if (ui::props::BeginTable("##TextureDetails"))
            {
                if (m_textureSize)
                    ui::props::Text("Size", (std::to_string(m_textureSize->first) + " x " + std::to_string(m_textureSize->second)).c_str());

                ui::props::Text("File", FormatFileSize(m_textureFileSize).c_str());
                ui::props::EndTable();
            }
        });

        const TextureID id = m_context.Session.GetAssets().Database().As<Texture>(info.Id);
        DisabledSection("Import Settings", false, [&] { DrawImportSettings(id, info); });
    }

    template <typename T>
    void AssetInspector::DrawImportSettings(TypedAssetID<T> id, const AssetInfo& info)
    {
        const T* asset = m_context.Session.GetAssets().Find(id);

        // Settings are of what was imported, which a file that never did has none of
        if (!asset)
        {
            ui::Text("The source file has to import to change how, see the console", ui::TextStyle::Muted);
            return;
        }

        // A copy, which an edit hands back whole
        typename AssetTraits<T>::Document document = AssetTraits<T>::DocumentOf(*asset);

        {
            const ui::Disabled disabled(info.ReadOnly);

            // What each setting is called, and what it does if that isn't clear, is the kind's to say
            const std::vector<FieldInfo> fields = documents::FieldsOf<T>();

            if (fields.empty())
            {
                ui::Text("No settings", ui::TextStyle::Muted);
            }
            else if (ui::props::BeginTable("##ImportSettings"))
            {
                const FieldWidgets widgets = MakeFieldWidgets(m_context);
                bool changed = false;

                for (const FieldInfo& field : fields)
                    changed = DrawField(field, &document, widgets) || changed;

                ui::props::EndTable();

                if (changed)
                {
                    m_context.Session.GetAssetEdits().Set(id, document);
                    m_context.Session.MarkEdited();
                }
            }
        }

        ui::Spacing();
        ui::Separator();

        // The settings an asset has been given are what it is edited to, so it is unsaved until they are applied
        const ui::Disabled disabled(info.ReadOnly || !m_context.Session.GetAssets().IsUnsaved(info.Id));
        const ui::Row row;

        if (ui::PrimaryButton("Apply"))
            m_context.ApplyImportSettings(info.Id);

        if (info.ReadOnly)
            ui::Tooltip("Built into the editor");

        if (ui::Button("Revert"))
            m_context.Reimport(info.Id);

        if (info.ReadOnly)
            ui::Tooltip("Built into the editor");
    }

    void AssetInspector::DrawCompanions(const AssetInfo& info)
    {
        if (info.Companions.empty())
            return;

        DisabledSection("Companions", false, [&]
        {
            const AssetDatabase& database = m_context.Session.GetAssets().Database();

            for (const AssetCompanion& companion : info.Companions)
            {
                const AssetInfo* asset = database.GetInfo(companion.Id);

                // One that was deleted stays on the list, as it isn't made again
                if (!asset)
                {
                    ui::Text(companion.Name + " (deleted)", ui::TextStyle::Muted);
                    continue;
                }

                if (ui::Selectable(std::filesystem::path(asset->Path).filename().string(), false))
                    m_context.Session.SelectAsset(companion.Id);
            }
        });
    }

    void AssetInspector::DrawMesh(const AssetInfo& info)
    {
        const MeshID id = m_context.Session.GetAssets().Database().As<Mesh>(info.Id);

        if (const Mesh* mesh = m_context.Session.GetAssets().Find(id))
        {
            uint64_t indices = 0;
            for (const SubMesh& subMesh : mesh->SubMeshes)
                indices += subMesh.IndexCount;

            DisabledSection("Details", false, [&]
            {
                if (!ui::props::BeginTable("##MeshDetails"))
                    return;

                const auto vector = [](const glm::vec3& v)
                {
                    std::array<char, 64> text{};
                    std::snprintf(text.data(), text.size(), "%.2f, %.2f, %.2f", v.x, v.y, v.z);
                    return std::string(text.data());
                };

                ui::props::Text("Triangles", std::to_string(indices / 3).c_str());
                ui::props::Text("Sub-meshes", std::to_string(mesh->SubMeshes.size()).c_str());
                ui::props::Text("Bounds Min", vector(mesh->Bounds.Min).c_str());
                ui::props::Text("Bounds Max", vector(mesh->Bounds.Max).c_str());
                ui::props::EndTable();
            });

            DisabledSection("Material Slots", false, [&]
            {
                for (const std::string& slot : mesh->MaterialSlots)
                    ui::Bullet(slot);
            });
        }
        else
        {
            ui::Text("This mesh can't be read, see the console", ui::TextStyle::Muted);
        }

        DrawCompanions(info);

        DisabledSection("Import Settings", false, [&] { DrawImportSettings(id, info); });
    }

    void AssetInspector::DrawShader(const AssetInfo& info)
    {
        const ShaderID id = m_context.Session.GetAssets().Database().As<Shader>(info.Id);

        if (const Shader* shader = m_context.Session.GetAssets().Find(id))
        {
            const ShaderInterface& shaderInterface = shader->Interface;

            if (!shaderInterface.Properties.empty())
            {
                DisabledSection("Properties", false, [&]
                {
                    for (const ShaderPropertyInfo* property : SortedByName(shaderInterface.Properties))
                        ui::Bullet(property->Name + " (" + std::to_string(property->Size) + " bytes)");
                });
            }

            if (!shaderInterface.Textures.empty())
            {
                DisabledSection("Textures", false, [&]
                {
                    for (const ShaderMaterialTexture* texture : SortedByName(shaderInterface.Textures))
                        ui::Bullet(texture->Name);
                });
            }
        }
        else
        {
            ui::Text("This shader doesn't compile, see the console", ui::TextStyle::Muted);
        }

        DisabledSection("Import Settings", false, [&] { DrawImportSettings(id, info); });
    }
}
