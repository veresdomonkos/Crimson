#include "crimson/editor/inspector/inspector_view.hpp"

#include <algorithm>
#include <cctype>
#include <string>

#include <entt/core/any.hpp>

#include <crimson/scene/scene_fragment.hpp>

#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    InspectorView::InspectorView(EditorContext& editor, AssetID asset)
        : m_editor(editor), m_asset(asset)
    {
        if (const AssetInfo* info = editor.Session.GetAssets().Database().GetInfo(asset))
        {
            if (const TypeRegistration* type = editor.Session.GetTypes().Find(info->Type))
                m_addons = editor.Plugins.MakeAddons(*type);
        }
    }

    InspectorView::InspectorView(EditorContext& editor, const TypeRegistration& type, Entity entity)
        : m_editor(editor), m_type(&type), m_entity(entity), m_addons(editor.Plugins.MakeAddons(type))
    {
    }

    void InspectorView::Draw()
    {
        m_titles.clear();

        if (m_type)
            DrawComponent();
        else
            DrawAsset();
    }

    void InspectorView::Leave()
    {
        // What it can still do to the asset, as the plugins' last words
        const AssetManager& assets = m_editor.Session.GetAssets();
        const AssetInfo* info = m_asset ? assets.Database().GetInfo(m_asset) : nullptr;
        const StoredRef stored = info ? assets.StoredObject(m_asset) : StoredRef{};

        if (!info || !stored)
            return;

        // The type can be taken back while the asset is shown, which leaves nothing for an addon to be told
        const TypeRegistration* type = m_editor.Session.GetTypes().Find(info->Type);
        if (!type)
            return;

        const bool ownObject = stored.Type == type && type->Value;

        entt::any working = ownObject ? type->Value->Copy(stored.Object) : entt::any{};
        InspectorDraw draw{ .Editor = m_editor, .Type = *type, .Asset = info, .Object = ownObject ? working.data() : nullptr, .ReadOnly = !CanEdit(*info) };

        for (const std::unique_ptr<InspectorAddon>& addon : m_addons)
            addon->Leave(draw);

        if (draw.Changed && ownObject && !draw.ReadOnly)
            ApplyChanges(m_asset, working.data());
    }

    void InspectorView::ApplyChanges(AssetID asset, const void* object)
    {
        m_editor.Session.GetAssetEdits().Set(asset, object);

        // A drop or a choice from a list is a step right away, a drag only when it is let go
        m_editor.Session.MarkEdited();

        // What it refers to now is to be there
        m_editor.Session.GetAssets().Load(asset);
    }

    bool InspectorView::DrawFields(InspectorDraw& draw, const TypeRegistration& type, void* object, bool isComponent)
    {
        if (!ui::props::BeginTable(type.Id.c_str()))
            return false;

        // An importer's fields can be about what its import made, like the materials that replace a mesh's
        const FieldWidgets widgets = MakeFieldWidgets(m_editor, draw.Asset && type.Importer ? draw.Asset->Id : AssetID{});

        bool changed = false;

        for (size_t index = 0; index < type.Fields.size(); ++index)
        {
            const FieldInfo& field = type.Fields[index];

            if (field.Visible && !field.Visible(object))
                continue;

            if (!DrawField(field, object, widgets))
                continue;

            changed = true;

            for (const std::unique_ptr<InspectorAddon>& addon : m_addons)
                addon->FieldChanged(draw, field);

            if (isComponent)
                AssignField(type, index, m_entity, m_editor.Session.GetAssets());
        }

        ui::props::EndTable();
        return changed;
    }

    void InspectorView::DrawSections(const SectionList& sections, const InspectorDraw& draw)
    {
        for (const SectionList::Entry& entry : sections.Entries())
        {
            if (entry.Title.empty())
            {
                const ui::Disabled disabled(entry.Edits && draw.ReadOnly);
                entry.Draw();
                continue;
            }

            const ui::Section section(entry.Title);
            if (!section)
                continue;

            m_titles.push_back(entry.Title);

            const ui::Disabled disabled(entry.Edits && draw.ReadOnly);
            entry.Draw();
        }
    }

    void InspectorView::DrawComponent()
    {
        const TypeRegistration& type = *m_type;
        void* component = type.Component->Get(m_entity);
        if (!component)
            return;

        const char* icon = TypeIcon(type, component);

        // What can be added can be removed, which every entity's own, like the transform, can't
        bool removed = false;

        {
            const ui::Section section(type.Name, icon ? icon : ui::icons::kEntity);

            if (const ui::ContextMenu menu; menu)
            {
                DrawValuesMenu(type);

                if (type.Component->Addable)
                {
                    ui::Separator();

                    if (ui::MenuItem("Remove Component"))
                        removed = true;
                }
            }

            if (section)
            {
                m_titles.push_back(type.Name);

                InspectorDraw draw{ .Editor = m_editor, .Type = type, .Entity = m_entity, .Object = component };

                if (DrawFields(draw, type, component, true))
                    m_editor.Session.MarkEdited();

                SectionList sections;
                for (const std::unique_ptr<InspectorAddon>& addon : m_addons)
                    addon->Sections(sections, draw);

                DrawSections(sections, draw);

                if (draw.Changed)
                    m_editor.Session.MarkEdited();
            }
        }

        if (removed)
        {
            type.Component->Remove(m_entity);
            m_editor.Session.MarkEdited();
        }
    }

    // The values of a component go through the clipboard as text, so they can be pasted in another scene or editor. The
    // clipboard is only read while the menu is open, which is when it is asked.
    void InspectorView::DrawValuesMenu(const TypeRegistration& type)
    {
        EditorContext& editor = m_editor;

        if (ui::MenuItem("Copy Values"))
            ui::input::SetClipboard(component_values::Write(type, m_entity, editor.Session.GetAssets().Context()));

        const std::string text = ui::input::GetClipboard();
        const TypeRegistration* held = component_values::TypeOf(text, editor.Session.GetTypes());

        // What comes from an instance's scene can't change, and an instance only saves its inline fields and no components
        const bool instanced = m_entity.HasComponent<InstancedComponent>();
        const bool instanceRoot = m_entity.HasComponent<SceneInstanceComponent>();

        const bool canPasteValues = held == &type && !instanced && (!instanceRoot || type.Component->InlineInFile);
        const bool canPasteNew = held && held->Component->Addable && !held->Component->Has(m_entity) && !instanced && !instanceRoot;

        const auto paste = [&editor, entity = m_entity, text]
        {
            editor.Deferred.emplace_back([&editor, entity, text]
            {
                editor.Session.GetSceneEdits().Record(entity);
                component_values::Paste(text, entity, editor.Session.GetScene(), editor.Session.GetAssets());
                editor.Session.MarkEdited();
            });
        };

        if (ui::MenuItem("Paste Values", {}, canPasteValues))
            paste();

        if (ui::MenuItem("Paste as New Component", {}, canPasteNew))
            paste();
    }

    void InspectorView::DrawAsset()
    {
        const AssetManager& assets = m_editor.Session.GetAssets();
        const AssetInfo* info = assets.Database().GetInfo(m_asset);
        const TypeRegistration* type = info ? m_editor.Session.GetTypes().Find(info->Type) : nullptr;

        if (!info || !type)
            return;

        const StoredRef stored = assets.StoredObject(m_asset);

        if (!stored)
        {
            std::string name(type->Name);
            std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            ui::Text("This " + name + " can't be read, see the console", ui::TextStyle::Muted);
            return;
        }

        const bool readOnly = !CanEdit(*info);

        // The asset's own object is edited as a copy, which is handed back whole
        const bool ownObject = stored.Type == type && type->Value;
        entt::any working = ownObject ? type->Value->Copy(stored.Object) : entt::any{};

        InspectorDraw draw{ .Editor = m_editor, .Type = *type, .Asset = info, .Object = ownObject ? working.data() : nullptr, .ReadOnly = readOnly };

        // A scene has no fields to draw as it is drawn by the Hierarchy and the Inspector's entity view
        if (ownObject)
        {
            const ui::Section section(type->Name);

            if (section)
            {
                m_titles.push_back(type->Name);

                const ui::Disabled disabled(readOnly);
                if (DrawFields(draw, *type, working.data(), false))
                    draw.Changed = true;
            }
        }

        // Fields that changed in a section of a plugin's
        SectionList sections;
        for (const std::unique_ptr<InspectorAddon>& addon : m_addons)
            addon->Sections(sections, draw);

        DrawSections(sections, draw);

        if (stored.Type->Importer)
            DrawImportSettings(*info, stored, readOnly);

        if (draw.Changed && ownObject && !readOnly)
            ApplyChanges(m_asset, working.data());
    }

    void InspectorView::DrawImportSettings(const AssetInfo& info, const StoredRef& stored, bool readOnly)
    {
        const ui::Section section("Import Settings");
        if (!section)
            return;

        m_titles.push_back("Import Settings");

        const TypeRegistration& importer = *stored.Type;
        entt::any settings = importer.Value->Copy(stored.Object);

        {
            const ui::Disabled disabled(readOnly);

            InspectorDraw draw{ .Editor = m_editor, .Type = importer, .Asset = &info, .Object = settings.data(), .ReadOnly = readOnly };

            if (importer.Fields.empty())
                ui::Text("No settings", ui::TextStyle::Muted);
            else if (DrawFields(draw, importer, settings.data(), false))
                draw.Changed = true;

            if (draw.Changed)
            {
                m_editor.Session.GetAssetEdits().Set(m_asset, settings.data());
                m_editor.Session.MarkEdited();
            }
        }

        // The settings are what the asset is edited to, so it is unsaved until they are applied
        const ui::Disabled disabled(readOnly || !m_editor.Session.GetAssets().IsUnsaved(m_asset));
        const ui::Row row;

        if (ui::PrimaryButton("Apply"))
            m_editor.ApplyImportSettings(m_asset);

        if (readOnly)
            ui::Tooltip("Built into the editor");

        if (ui::Button("Revert"))
            m_editor.Reimport(m_asset);

        if (readOnly)
            ui::Tooltip("Built into the editor");
    }
}
