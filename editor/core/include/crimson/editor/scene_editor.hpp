#pragma once
#include <concepts>
#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/types/any_value.hpp>

namespace crimson
{
    class AssetManager;
}

namespace crimson::editor
{
    class EditHistory;
    class Selection;

    // The one way the editor changes the open scene. Panels have a const scene, so what they change goes through here, which
    // makes the change and records how to undo it. What the change refers to is loaded, to be there when it is drawn.
    //
    // An entity that is given only says which one is meant. One that is gone makes the call do nothing. What is inside an
    // instance is its scene's, so nothing here changes it. A step is called what the call says, or by what it does.
    class SceneEditor
    {
    public:
        SceneEditor(Scene& scene, EditHistory& history, AssetManager& assets, Selection& selection)
            : m_scene(scene), m_history(history), m_assets(assets), m_selection(selection) {}

        SceneEditor(const SceneEditor&) = delete;
        SceneEditor& operator=(const SceneEditor&) = delete;

        // The asset the scene is open from, which its edits make unsaved. Empty for a scene with no asset.
        void SetDocument(SceneID document) { m_document = document; }

        // Runs change on a copy of the component, and writes that back only if it is different, so a frame that changes nothing
        // is no edit. Returns whether it was one, which it isn't for an entity without the component.
        bool Edit(ConstEntity entity, const TypeInfo& component, const std::function<void(MutAnyPtr)>& change, std::string_view step = {});

        template <AuthoredComponent T, std::invocable<T&> F>
        bool Edit(ConstEntity entity, F&& change, std::string_view step = {})
        {
            return Edit(entity, TypeOf<T>(), [&change](MutAnyPtr component) { std::forward<F>(change)(component.As<T>()); }, step);
        }

        // Gives the entity the component, or replaces the one it has
        void Put(ConstEntity entity, AnyValue component, std::string_view step = {});
        void Remove(ConstEntity entity, const TypeInfo& component, std::string_view step = {});

        // These give what they made, which is nothing if the parent is gone or the scene would contain itself. Making something
        // doesn't select it.
        ConstEntity Create(std::string name, ConstEntity parent);
        ConstEntity CreateInstance(SceneID source, ConstEntity parent);
        std::vector<ConstEntity> Duplicate(std::span<const ConstEntity> entities);
        std::vector<ConstEntity> Paste(std::string_view text, ConstEntity parent, size_t index);

        // What is under it goes with it
        void Destroy(ConstEntity entity);

        // Puts the entity under the parent, or at the top for none, at the index among its children counted without the entity
        // itself. It stays where it is in the world. Returns false, and changes nothing, where Scene::Move does.
        bool Place(ConstEntity entity, ConstEntity parent, size_t index);

        void SetSettings(const SceneSettings& settings);
    private:
        // The scene's own entity for one that was given
        [[nodiscard]] Entity Own(ConstEntity entity);

        void Write(Entity entity, const TypeInfo& component, AnyValue after, std::string step);
        std::vector<ConstEntity> RecordCreated(std::span<const Entity> created, const std::string& step);

        Scene& m_scene;
        EditHistory& m_history;
        AssetManager& m_assets;
        Selection& m_selection;
        SceneID m_document;
    };
}
