#pragma once
#include <memory>
#include <string>
#include <vector>

#include <crimson/asset_manager/asset_types.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/types/type_registry.hpp>

#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/inspector/type_plugin.hpp"

namespace crimson::editor
{
    // The Inspector's view of one registered object, an asset or a component of an entity, drawn from what its type
    // registered: its fields, and for an asset what is imported with. What a type needs besides is added by the plugins that
    // handle it. The view keeps what they keep, so it is bound to one object, and is made again for another. It can be
    // drawn anywhere, like beside a material slot.
    //
    // An asset's Inspector is the same as a component's: a section of fields, the sections its plugins add, and for an imported
    // one its "Import Settings" with Apply and Revert, which are enabled while the settings were changed. A data asset is
    // edited in place and saved with the rest, and what can't be changed, like an engine asset or a sub-asset, is drawn disabled.
    class InspectorView
    {
    public:
        // A data asset, or one that is imported. The view is drawn for the asset, and is still after it is gone.
        InspectorView(EditorContext& editor, AssetID asset);

        // A component the entity has
        InspectorView(EditorContext& editor, const TypeRegistration& type, Entity entity);

        InspectorView(const InspectorView&) = delete;
        InspectorView& operator=(const InspectorView&) = delete;

        void Draw();

        // Call when it won't be drawn anymore, for the plugins to finish what is pending
        void Leave();

        [[nodiscard]] bool IsFor(AssetID asset) const { return m_asset && m_asset == asset; }
        [[nodiscard]] bool IsFor(const TypeRegistration& type, Entity entity) const { return m_type == &type && m_entity == entity; }

        // The titles of the sections drawn last, in order
        [[nodiscard]] const std::vector<std::string>& SectionTitles() const { return m_titles; }
    private:
        void DrawAsset();
        void DrawComponent();

        // Copy and paste of the component's values, in its context menu
        void DrawValuesMenu(const TypeRegistration& type);

        // The fields of the object that are visible, in a table of rows. Returns whether any changed, which the addons are told
        // of and, for a component, the type's hooks run for.
        bool DrawFields(InspectorDraw& draw, const TypeRegistration& type, void* object, bool isComponent);

        void DrawSections(const SectionList& sections, const InspectorDraw& draw);
        void DrawImportSettings(const AssetInfo& info, const StoredRef& stored, bool readOnly);

        // Makes what changed an edit of the asset, and loads what it refers to now
        void ApplyChanges(AssetID asset, const void* object);

        EditorContext& m_editor;
        AssetID m_asset;
        const TypeRegistration* m_type = nullptr; // of the component
        Entity m_entity;

        std::vector<std::unique_ptr<InspectorAddon>> m_addons;
        std::vector<std::string> m_titles;
    };
}
