#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glm/vec3.hpp>

#include <crimson/assets/asset_types.hpp>
#include <crimson/renderer/resource_handles.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/types/type_registry.hpp>

#include "crimson/editor/editor_context.hpp"

namespace crimson::editor
{
    // What a plugin's code is given while a registered object is drawn in the Inspector: the object itself, which is the
    // component of an entity or a copy of what an asset stores, and the type that says what it is. The target is only
    // there while it is drawn, as it points into what is being changed.
    struct InspectorDraw
    {
        EditorContext& Editor;
        const TypeInfo& Type;
        const AssetInfo* Asset = nullptr; // for an asset
        crimson::Entity Entity;           // for a component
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

        // Whether it draws the fields of an object of the type itself, which DrawFields does with a row for each in the table
        // that is open. It returns the ones that changed. The defaults are an object with its default values.
        [[nodiscard]] virtual bool DrawsFields() const { return false; }
        [[nodiscard]] virtual std::vector<const FieldInfo*> DrawFields(EditorContext& editor, MutAnyPtr owner, ConstAnyPtr defaults) const { (void)editor; (void)owner; (void)defaults; return {}; }

        // After the editor gave a component's field a value, in the Inspector or with an asset dropped in the Scene view, to set
        // what follows from it. Not when a scene is read or on undo, so the defaults it sets are set once.
        virtual void FieldAssigned(const FieldInfo& field, MutAnyPtr owner, const AssetManager& assets) const { (void)field; (void)owner; (void)assets; }

        // Whether the type's assets can be opened, from the Assets panel, and whether this one can
        [[nodiscard]] virtual bool HasOpen() const { return false; }
        [[nodiscard]] virtual bool CanOpen(const AssetInfo& asset, EditorContext& editor) const { (void)asset; (void)editor; return HasOpen(); }
        virtual void Open(const AssetInfo& asset, EditorContext& editor) const { (void)asset; (void)editor; }

        // The picture the asset is shown as, or none for its icon. Only for what is on screen.
        [[nodiscard]] virtual TextureHandle Thumbnail(const AssetInfo& asset, EditorContext& editor) const { (void)asset; (void)editor; return {}; }

        // Whether dropping an asset of the type in the Scene view does something of its own, which is what DropInViewport
        // does at the place on the ground that was dropped at
        [[nodiscard]] virtual bool DropsInViewport() const { return false; }
        virtual void DropInViewport(const AssetInfo& asset, EditorContext& editor, const glm::vec3& position) const { (void)asset; (void)editor; (void)position; }
    };

    // The plugins, which the editor lists once (MakeTypePlugins). They are asked in that order, and the first that handles
    // a type answers.
    class TypePlugins
    {
    public:
        explicit TypePlugins(std::vector<std::unique_ptr<TypePlugin>> plugins) : m_plugins(std::move(plugins)) {}

        // The first plugin that handles the type, or null
        [[nodiscard]] const TypePlugin* For(const TypeInfo& type) const;

        // The addons of every plugin that handles the type
        [[nodiscard]] std::vector<std::unique_ptr<InspectorAddon>> MakeAddons(const TypeInfo& type) const;

        // These look the asset's type up, and do nothing for one without a plugin
        [[nodiscard]] bool HasOpen(const AssetInfo& asset, const TypeRegistry& types) const;
        [[nodiscard]] bool CanOpen(const AssetInfo& asset, EditorContext& editor) const;
        void Open(const AssetInfo& asset, EditorContext& editor) const;
        [[nodiscard]] TextureHandle Thumbnail(const AssetInfo& asset, EditorContext& editor) const;
        [[nodiscard]] bool DropsInViewport(const TypeInfo& type, const TypeRegistry& types) const;
        void DropInViewport(const AssetInfo& asset, EditorContext& editor, const glm::vec3& position) const;
    private:
        std::vector<std::unique_ptr<TypePlugin>> m_plugins;
        mutable std::unordered_map<const TypeInfo*, const TypePlugin*> m_cache;
    };

    // The editor's custom Inspector code, written in type_plugins.cpp, the one place that lists it
    [[nodiscard]] TypePlugins MakeTypePlugins();
}
