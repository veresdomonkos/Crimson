#pragma once
#include <memory>
#include <string>
#include <vector>

#include <crimson/assets/asset_types.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/types/type_registry.hpp>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"

namespace crimson::editor
{
    // The Inspector's view of one registered object, an asset or a component of an entity, drawn from what its type
    // registered: its fields, and for an asset what is imported with. What a type needs besides is added by the plugins that
    // handle it. The view keeps what they keep, so it is bound to one object, and is made again for another. It can be
    // drawn anywhere, like beside a material slot.
    //
    // An asset's Inspector is the same as a component's: a section of fields, the sections its plugins add, and for an imported
    // one its "Import Settings" with Apply and Revert, which are enabled while the settings differ from the applied ones: they are
    // edited as a draft, which Apply makes the settings and Revert drops. A data asset is edited in place and saved with the
    // rest, and what can't be changed, like an engine asset, an imported asset or a sub-asset, is drawn disabled.
    class InspectorView
    {
    public:
        // A data asset, or one that is imported. The view is drawn for the asset, and is still after it is gone.
        InspectorView(EditorContext& editor, AssetID asset);

        // A component of the entity, which draws nothing in a section while the entity doesn't have it
        InspectorView(EditorContext& editor, const TypeInfo& type, ConstEntity entity);

        InspectorView(const InspectorView&) = delete;
        InspectorView& operator=(const InspectorView&) = delete;

        void Draw();

        // A component of the Inspector's header slot instead of a section: its fields without labels, filling the rest of the
        // row the caller made. An entity without the component shows the value it is given, and only gets the component
        // for another one, not when the edit goes back to what was shown.
        void DrawInHeader(const AnyValue& whenNone);

        // Call when it won't be drawn anymore, for the plugins to finish what is pending
        void Leave();

        [[nodiscard]] bool IsFor(AssetID asset) const { return m_asset && m_asset == asset; }
        [[nodiscard]] bool IsFor(const TypeInfo& type, ConstEntity entity) const { return m_type == &type && m_entity == entity; }

        // The titles of the sections drawn last, in order
        [[nodiscard]] const std::vector<std::string>& SectionTitles() const { return m_titles; }
    private:
        void DrawAsset();
        void DrawComponent();

        // Copy and paste of the component's values, in its context menu
        void DrawValuesMenu(const TypeInfo& type);

        // The fields of the object that no section draws, in a table of rows. Returns the ones that changed, which the addons are
        // told of and, for a component, FinishAssign is called for once it is drawn.
        std::vector<const FieldInfo*> DrawFields(InspectorDraw& draw);

        void DrawSections(const SectionList& sections, const InspectorDraw& draw);
        void DrawImportSettings(const AssetInfo& info, ConstAnyPtr applied);

        // Makes the asset what the copy of it is that was drawn
        void ApplyChanges(ConstAnyPtr object);

        EditorContext& m_editor;
        AssetID m_asset;
        const TypeInfo* m_type = nullptr; // of the component
        ConstEntity m_entity;

        // The import settings as they are being edited, and as they were applied when it began, which it is dropped on a change of
        AnyValue m_settingsDraft;
        AnyValue m_settingsBase;

        // What the header showed for the missing component when the field that is being edited was first changed
        AnyValue m_shownForNone;

        std::vector<std::unique_ptr<InspectorAddon>> m_addons;
        std::vector<std::string> m_titles;
    };
}
