#include "crimson/editor/inspector/inspector_view.hpp"

#include <algorithm>
#include <cassert>
#include <string>
#include <utility>

#include <crimson/assets/asset_builder.hpp>
#include <crimson/assets/asset_fields.hpp>
#include <crimson/core/lowercase.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/scene_fragment.hpp>

#include "crimson/editor/component_edits.hpp"
#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/panels/kind_look.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // One row for each of the import's outputs of the type the map has ids of, which shows the sub-asset itself while the map
    // has no row for it
    static bool DrawSubAssetRows(EditorContext& context, const std::string& label, MutAnyPtr value, AssetID source)
    {
        const MapAccess& map = value.Type()->Map;
        const AssetIdAccess& asset = map.Element->AssetId;
        const AssetDatabase& database = context.Session.GetAssets().Database();

        std::vector<std::string> names;
        for (const ImportedOutput& output : database.OutputsOf(source))
        {
            if (output.Type == asset.Refers)
                names.push_back(output.Name);
        }

        if (names.empty() || !ui::props::BeginList(label.c_str(), names.size()))
            return false;

        bool changed = false;

        for (size_t index = 0; index < names.size(); ++index)
        {
            const ui::IdScope scope(static_cast<int>(index));
            const std::string& name = names[index];
            const AssetID own = AssetID::FromName(source, name);

            const ConstAnyPtr row = map.Find(value, name);
            AssetID picked = row ? asset.Get(row) : own;

            // An empty row is none, and a reset goes back to the sub-asset
            if (!DrawAssetRow(context, name, *asset.Refers, picked, { .Reset = own, .Imported = own }))
                continue;

            if (picked != own)
            {
                changed = SetSubAssetRow(value, name, picked, database) || changed;
                continue;
            }

            map.Erase(value, name);
            changed = true;
        }

        ui::props::EndList();
        return changed;
    }

    InspectorView::InspectorView(EditorContext& editor, AssetID asset)
        : m_editor(editor), m_asset(asset)
    {
        if (const AssetInfo* info = editor.Session.GetAssets().Database().GetInfo(asset))
        {
            if (const TypeInfo* type = editor.Session.GetTypes().Listed(info->Type))
                m_addons = editor.Plugins.MakeAddons(*type);
        }
    }

    InspectorView::InspectorView(EditorContext& editor, const TypeInfo& type, ConstEntity entity)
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
        const ConstAnyPtr stored = info ? assets.Find(m_asset) : ConstAnyPtr();

        if (!info || !stored)
            return;

        // The type can be taken back while the asset is shown, which leaves nothing for an addon to be told
        const TypeInfo* type = m_editor.Session.GetTypes().Listed(info->Type);
        if (!type)
            return;

        const bool ownObject = !info->Importer && type->Object.Clone;

        AnyValue working = ownObject ? AnyValue::CopyOf(stored) : AnyValue();
        InspectorDraw draw{ .Editor = m_editor, .Type = *type, .Asset = info, .ReadOnly = !m_editor.Session.GetAssetEditor().CanEdit(m_asset) };

        const auto leave = [&](MutAnyPtr target)
        {
            draw.Target = target;

            for (const std::unique_ptr<InspectorAddon>& addon : m_addons)
                addon->Leave(draw);
        };

        if (ownObject)
            working.Patch(leave);
        else
            leave({});

        if (draw.Changed && ownObject && !draw.ReadOnly)
            ApplyChanges(working.View());
    }

    void InspectorView::ApplyChanges(ConstAnyPtr object)
    {
        m_editor.Session.GetAssetEditor().Edit(m_asset, [&](MutAnyPtr stored) { object.Type()->Object.Assign(stored, object); });
    }

    std::vector<const FieldInfo*> InspectorView::DrawFields(InspectorDraw& draw)
    {
        const TypeInfo& type = draw.Type;

        if (!ui::props::BeginRows(type.Id.c_str()))
            return {};

        const AnyValue defaults = AnyValue::New(type);
        const ImporterInfo* importer = ImporterOf(type);

        // A plugin draws its own, at the field's place or in a section. An importer's sub-assets are listed below.
        const auto drawOwn = [&](const FieldInfo& field)
        {
            if (importer)
                return std::ranges::contains(importer->SubAssets, field.Key, &SubAssetKind::Field);

            if (!m_editor.Plugins.DrawsField(field))
                return false;

            for (const std::unique_ptr<InspectorAddon>& addon : m_addons)
                addon->DrawField(draw, field);

            return true;
        };

        std::vector<const FieldInfo*> changed = editor::DrawFields(m_editor, draw.Target, defaults.View(), drawOwn);

        // What a model hands out for what its import made, under its other settings
        if (importer)
        {
            for (const SubAssetKind& kind : importer->SubAssets)
            {
                const FieldInfo& field = *type.FindField(kind.Field);
                if (DrawSubAssetRows(m_editor, field.Hints.Label, field.In(draw.Target), draw.Asset->Id))
                    changed.push_back(&field);
            }
        }

        ui::props::EndRows();

        for (const FieldInfo* field : changed)
        {
            for (const std::unique_ptr<InspectorAddon>& addon : m_addons)
                addon->FieldChanged(draw, *field);
        }

        return changed;
    }

    void InspectorView::DrawSections(const SectionList& sections, const InspectorDraw& draw)
    {
        for (const SectionList::Entry& entry : sections.Entries())
        {
            if (entry.Title.empty())
            {
                const ui::ReadOnly lock(entry.Edits && draw.ReadOnly);
                entry.Draw();
                continue;
            }

            const ui::Section section(entry.Title);
            if (!section)
                continue;

            m_titles.push_back(entry.Title);

            const ui::ReadOnly lock(entry.Edits && draw.ReadOnly);
            entry.Draw();
        }
    }

    void InspectorView::DrawComponent()
    {
        const TypeInfo& type = *m_type;
        if (!m_entity.Has(type))
            return;

        // What comes from an instance's scene is only changed by opening that scene
        const ui::Disabled disabled(!IsOwn(m_entity, type));

        const char* icon = TypeIcon(type, m_entity.Find(type));

        // What can be added can be removed, which every entity's own, like the transform, can't
        bool removed = false;

        {
            const ui::Section section(type.Name, icon ? icon : ui::icons::kShader, ComponentColor(type));

            if (const ui::ContextMenu menu; menu)
            {
                DrawValuesMenu(type);

                if (ComponentOf(type)->Addable)
                {
                    ui::MenuSeparator();

                    const TypeInfo* object = m_entity.GetEntities()->RequiredBy(m_entity.GetRaw(), type);
                    if (ui::MenuItem("Remove Component", object ? "the " + object->Name + " requires it" : "", !object))
                        removed = true;
                }
            }

            if (section)
            {
                m_titles.push_back(type.Name);

                // Drawn on the copy that is edited, which is written back only if something changed it
                m_editor.Session.GetSceneEditor().Edit(m_entity, type, [&](MutAnyPtr component)
                {
                    InspectorDraw draw{ .Editor = m_editor, .Type = type, .Entity = m_entity, .Target = component };

                    const std::vector<const FieldInfo*> changed = DrawFields(draw);

                    SectionList sections;
                    for (const std::unique_ptr<InspectorAddon>& addon : m_addons)
                        addon->Sections(sections, draw);

                    DrawSections(sections, draw);

                    // What follows from the fields that changed, on the copy, so the write is one
                    for (const FieldInfo* field : changed)
                        FinishAssign(m_editor.Plugins, *field, component, m_editor.Session.GetAssetEditor());
                });
            }
        }

        if (removed)
            m_editor.Session.GetSceneEditor().Remove(m_entity, type);
    }

    void InspectorView::DrawInHeader(const AnyValue& whenNone)
    {
        const TypeInfo& type = *m_type;
        assert(whenNone.Type() == &type);

        const ConstAnyPtr own = m_entity.Find(type);
        AnyValue value = AnyValue::CopyOf(own ? own : whenNone.View());
        bool changed = false;

        const AnyValue defaults = AnyValue::New(type);
        const ui::Disabled disabled(!IsOwn(m_entity, type));

        value.Patch([&](MutAnyPtr component)
        {
            for (const FieldInfo& field : type.Fields)
            {
                if (!DrawField(m_editor, field, component, defaults.View(), true))
                    continue;

                FinishAssign(m_editor.Plugins, field, component, m_editor.Session.GetAssetEditor());
                changed = true;
            }
        });

        if (!changed)
            return;

        SceneEditor& scene = m_editor.Session.GetSceneEditor();
        const std::string step = "Edit " + type.Name; // one for all that is typed, also when the first letter adds it

        if (Equal(value.View(), whenNone.View()))
            scene.Remove(m_entity, type, step);
        else
            scene.Put(m_entity, std::move(value), step);
    }

    // The values of a component go through the clipboard as text, so they can be pasted in another scene or editor. The
    // clipboard is only read while the menu is open, which is when it is asked.
    void InspectorView::DrawValuesMenu(const TypeInfo& type)
    {
        EditorContext& editor = m_editor;

        if (ui::MenuItem("Copy Values"))
            ui::input::SetClipboard(component_values::Write(type, m_entity, editor.Session.GetAssets().Database()));

        const std::string text = ui::input::GetClipboard();
        const TypeInfo* held = component_values::TypeOfText(text, editor.Session.GetTypes());

        const bool canPasteValues = held == &type && IsOwn(m_entity, type);
        const bool canPasteNew = held && ComponentOf(*held)->Addable && !m_entity.Has(*held) && CanAddTo(m_entity);

        const auto paste = [&editor, entity = m_entity, text]
        {
            editor.Deferred.emplace_back([&editor, entity, text]
            {
                editor.Session.GetSceneEditor().Put(entity, component_values::Read(text, editor.Session.GetScene(), editor.Session.GetAssets()), "Paste Values");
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
        const TypeInfo* type = info ? m_editor.Session.GetTypes().Listed(info->Type) : nullptr;

        if (!info || !type)
            return;

        const ConstAnyPtr stored = assets.Find(m_asset);

        if (!stored)
        {
            ui::props::Note("This " + Lowercase(type->Name) + " can't be read, see the console");
            return;
        }

        const bool readOnly = !m_editor.Session.GetAssetEditor().CanEdit(m_asset);

        // The asset's own object is edited as a copy, which is handed back whole. An imported one has none to edit, as it is
        // made from its source.
        const bool ownObject = !info->Importer && type->Object.Clone;
        AnyValue working = ownObject ? AnyValue::CopyOf(stored) : AnyValue();

        InspectorDraw draw{ .Editor = m_editor, .Type = *type, .Asset = info, .ReadOnly = readOnly };

        const auto drawObject = [&](MutAnyPtr target)
        {
            draw.Target = target;

            // A scene has no fields to draw as it is drawn by the Hierarchy and the Inspector's entity view
            if (ownObject)
            {
                const ui::Section section(type->Name);

                if (section)
                {
                    m_titles.push_back(type->Name);

                    const ui::ReadOnly lock(readOnly);
                    if (!DrawFields(draw).empty())
                        draw.Changed = true;
                }
            }

            // Fields that changed in a section of a plugin's
            SectionList sections;
            for (const std::unique_ptr<InspectorAddon>& addon : m_addons)
                addon->Sections(sections, draw);

            DrawSections(sections, draw);
        };

        if (ownObject)
            working.Patch(drawObject);
        else
            drawObject({});

        if (const ConstAnyPtr applied = assets.FindSettings(m_asset))
            DrawImportSettings(*info, applied);

        if (draw.Changed && ownObject && !readOnly)
            ApplyChanges(working.View());
    }

    void InspectorView::DrawImportSettings(const AssetInfo& info, ConstAnyPtr applied)
    {
        const ui::Section section("Import Settings");
        if (!section)
            return;

        m_titles.push_back("Import Settings");

        const TypeInfo& importer = *applied.Type();
        const bool readOnly = !m_editor.Session.GetAssets().CanPatchSettings(m_asset);

        // A draft is of the settings it began from, so it goes when they are applied or replaced
        if (m_settingsDraft && !Equal(m_settingsBase.View(), applied))
            m_settingsDraft = {};

        AnyValue settings = AnyValue::CopyOf(m_settingsDraft ? m_settingsDraft.View() : applied);

        {
            const ui::ReadOnly lock(readOnly);

            InspectorDraw draw{ .Editor = m_editor, .Type = importer, .Asset = &info, .ReadOnly = readOnly };

            settings.Patch([&](MutAnyPtr target)
            {
                draw.Target = target;

                if (importer.Fields.empty())
                    ui::props::Note("No settings");
                else if (!DrawFields(draw).empty())
                    draw.Changed = true;
            });

            if (draw.Changed)
            {
                m_settingsBase = AnyValue::CopyOf(applied);
                m_settingsDraft = std::move(settings);
            }
        }

        // Apply and Revert are for settings that were changed and aren't applied
        const bool changed = m_settingsDraft && !Equal(m_settingsDraft.View(), applied);

        const ui::Disabled disabled(readOnly || !changed);
        ui::Spacing();

        ui::Row row;
        row.PushRight(ui::ButtonWidth("Revert") + ui::ItemSpacing().x + ui::ButtonWidth("Apply"));

        if (ui::Button("Revert"))
            m_settingsDraft = {};

        if (readOnly)
            ui::Tooltip("Built into the editor");

        if (ui::PrimaryButton("Apply"))
            m_editor.ApplyImportSettings(m_asset, m_settingsDraft);

        if (readOnly)
            ui::Tooltip("Built into the editor");
    }
}
