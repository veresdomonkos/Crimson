#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <crimson/assets/asset_types.hpp>
#include <crimson/renderer/resource_handles.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/reflection/type_registry.hpp>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/gizmos/gizmos.hpp"

namespace crimson::editor
{
    class Handles;

    // What a plugin's code is given while a registered object is drawn in the Inspector: the object itself, which is the
    // component of an entity or a copy of what an asset stores, and the type that says what it is. The target is only
    // there while it is drawn, as it points into what is being changed.
    struct InspectorDraw
    {
        EditorContext& Editor;
        const TypeInfo& Type;
        const AssetInfo* Asset = nullptr; // for an asset
        ConstEntity Entity;               // for a component
        MutAnyPtr Target;

        // What is drawn can't be changed, as an engine asset's can't. Sections that edit are drawn disabled.
        bool ReadOnly = false;

        // Set by what changed the object, for it to be made an edit once it is drawn
        bool Changed = false;
    };

    // The sections a plugin adds to what is drawn, after the fields
    class SectionList
    {
    public:
        struct Entry
        {
            std::string Title; // empty for none, which draws what it has without a header
            bool Edits = false; // drawn disabled while what is drawn can't be changed
            std::function<void()> Draw;
        };

        void Add(std::string title, bool edits, std::function<void()> draw)
        {
            m_entries.push_back({ std::move(title), edits, std::move(draw) });
        }

        [[nodiscard]] const std::vector<Entry>& Entries() const { return m_entries; }
    private:
        std::vector<Entry> m_entries;
    };

    // What a plugin gives to the view of one object, and keeps while the view is: the state a custom editor needs, like a
    // picker that is open
    class InspectorAddon
    {
    public:
        virtual ~InspectorAddon() = default;

        // After the generic fields changed one of the object's
        virtual void FieldChanged(InspectorDraw& draw, const FieldInfo& field) { (void)draw; (void)field; }

        virtual void Sections(SectionList& sections, InspectorDraw& draw) { (void)sections; (void)draw; }

        // For a field the plugin draws (DrawsField), at the field's place among the others. Nothing for one that a section
        // shows.
        virtual void DrawField(InspectorDraw& draw, const FieldInfo& field) { (void)draw; (void)field; }

        // When the view goes, as another object is selected. It can still change the object.
        virtual void Leave(InspectorDraw& draw) { (void)draw; }
    };

    // Custom editor code for the types it handles, which is all the Inspector, the Assets panel and the Scene view need
    // that isn't the same for every type. Everything a type has to say about itself is its registration, so a type with no
    // plugin is drawn from that, and none of this is needed.
    class TypePlugin
    {
    public:
        virtual ~TypePlugin() = default;

        [[nodiscard]] virtual bool Handles(const TypeInfo& type) const = 0;

        // What it adds to the view of an object of a type it handles. Null for nothing.
        [[nodiscard]] virtual std::unique_ptr<InspectorAddon> MakeAddon() const { return nullptr; }

        // Whether its addon draws the field, at its place (DrawField) or in a section, so it has no generic row
        [[nodiscard]] virtual bool DrawsField(const FieldInfo& field) const { (void)field; return false; }

        // After the editor gave a component's field a value, in the Inspector or with an asset dropped in the Scene view, to set
        // what follows from it. Not when a scene is read or on undo, so the defaults it sets are set once.
        virtual void FieldAssigned(const FieldInfo& field, MutAnyPtr owner, const AssetManager& assets) const { (void)field; (void)owner; (void)assets; }

        // Whether IconOfGizmo ever gives one, for the Scene view's Gizmos menu
        [[nodiscard]] virtual bool HasIcon() const { return false; }

        // The icon the Scene view draws for an entity with this component, or none
        [[nodiscard]] virtual std::optional<GizmoIcon> IconOfGizmo(ConstAnyPtr component) const { (void)component; return {}; }

        // Whether DrawGizmos draws anything, for the Scene view's Gizmos menu
        [[nodiscard]] virtual bool HasShapes() const { return false; }

        // The component's shapes in the Scene view: of the selected entity and what is under it, or of all, by the menu
        virtual void DrawGizmos(Gizmos& gizmos, ConstAnyPtr component) const { (void)gizmos; (void)component; }

        // Its handles, for the selected entity only, with the Edit shape tool. It is given a copy of the component, which is
        // saved as an edit when a handle moved.
        virtual void EditGizmos(editor::Handles& handles, MutAnyPtr component) const { (void)handles; (void)component; }

        // Whether the type's assets can be opened, from the Assets panel, and whether this one can
        [[nodiscard]] virtual bool HasOpen() const { return false; }
        [[nodiscard]] virtual bool CanOpen(const AssetInfo& asset, EditorContext& editor) const { (void)asset; (void)editor; return HasOpen(); }
        virtual void Open(const AssetInfo& asset, EditorContext& editor) const { (void)asset; (void)editor; }

        // Whether the Inspector shows the picture large, so that the heading over it has the icon
        [[nodiscard]] virtual bool ShowsPictureLarge() const { return false; }

        // The picture the asset is shown as, or none for its icon. Only for what is on screen.
        [[nodiscard]] virtual TextureHandle Thumbnail(const AssetInfo& asset, EditorContext& editor) const { (void)asset; (void)editor; return {}; }

        // Whether dropping an asset of the type makes an entity in its own way, which MakeFromDrop does under the parent. It
        // gives nothing where it can't, and the caller puts it where it was dropped and selects it.
        [[nodiscard]] virtual bool MakesFromDrop() const { return false; }
        [[nodiscard]] virtual ConstEntity MakeFromDrop(const AssetInfo& asset, EditorContext& editor, ConstEntity parent) const { (void)asset; (void)editor; (void)parent; return {}; }
    };

    // The plugins, which the editor lists once (MakeTypePlugins). They are asked in that order, and the first that handles
    // a type answers.
    class TypePlugins
    {
    public:
        explicit TypePlugins(std::vector<std::unique_ptr<TypePlugin>> plugins) : m_plugins(std::move(plugins)) {}

        // The first plugin that handles the type, or null
        [[nodiscard]] const TypePlugin* For(const TypeInfo& type) const;

        // Where one of them is in the list, which is the order things from them are shown in
        [[nodiscard]] size_t PlaceOf(const TypePlugin& plugin) const;

        // The addons of every plugin that handles the type
        [[nodiscard]] std::vector<std::unique_ptr<InspectorAddon>> MakeAddons(const TypeInfo& type) const;

        // Whether one of those addons draws the field
        [[nodiscard]] bool DrawsField(const FieldInfo& field) const;

        // These look the asset's type up, and do nothing for one without a plugin
        [[nodiscard]] bool HasOpen(const AssetInfo& asset, const TypeRegistry& types) const;
        [[nodiscard]] bool CanOpen(const AssetInfo& asset, EditorContext& editor) const;
        void Open(const AssetInfo& asset, EditorContext& editor) const;
        [[nodiscard]] TextureHandle Thumbnail(const AssetInfo& asset, EditorContext& editor) const;
        [[nodiscard]] bool MakesFromDrop(const TypeInfo& type, const TypeRegistry& types) const;
        [[nodiscard]] ConstEntity MakeFromDrop(const AssetInfo& asset, EditorContext& editor, ConstEntity parent) const;
    private:
        std::vector<std::unique_ptr<TypePlugin>> m_plugins;
        mutable std::unordered_map<const TypeInfo*, const TypePlugin*> m_cache;
    };

    // The editor's custom Inspector code, written in type_plugins.cpp, the one place that lists it
    [[nodiscard]] TypePlugins MakeTypePlugins();
}
