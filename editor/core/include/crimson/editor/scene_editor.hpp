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
#include <crimson/reflection/any_value.hpp>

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
    // instance is its scene's, and so is what an instance has besides its own values (IsOwn), so nothing here but Unpack changes
    // it, and nothing can be made there or put there. A step is called what the call says, or by what it does.
    class SceneEditor
    {
    public:
        // Without a history nothing is recorded, so nothing can be undone, as in a scene that is thrown away
        SceneEditor(Scene& scene, EditHistory* history, AssetManager& assets, Selection& selection)
            : m_scene(scene), m_history(history), m_assets(assets), m_selection(selection) {}

        SceneEditor(const SceneEditor&) = delete;
        SceneEditor& operator=(const SceneEditor&) = delete;

        // The asset the scene is open from, which its edits make unsaved. Empty for a scene with no asset.
        void SetDocument(SceneID document) { m_document = document; }
        [[nodiscard]] SceneID GetDocument() const { return m_document; }

        // Told of each component that was written here, as a running scene has others that write to it too, and have to know. An
        // empty one ends it.
        void SetAfterWrite(std::function<void(Entity entity, const TypeInfo& component)> tell) { m_afterWrite = std::move(tell); }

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

        // These give what they made, which is nothing if the parent is gone or can have nothing added (CanAddTo), or the scene
        // would contain itself. Making something doesn't select it.
        ConstEntity Create(std::string name, ConstEntity parent);
        ConstEntity CreateInstance(SceneID source, ConstEntity parent);
        std::vector<ConstEntity> Duplicate(std::span<const ConstEntity> entities);
        std::vector<ConstEntity> Paste(std::string_view text, ConstEntity parent, size_t index);

        // What is under it goes with it. Nothing for the scene's root.
        void Destroy(ConstEntity entity);

        // Puts the entity under the parent, at the index among its children counted without the entity itself. It stays where it
        // is in the world. Returns false, and changes nothing, where Scene::Move does, and for a parent nothing can be added to.
        bool Place(ConstEntity entity, ConstEntity parent, size_t index);

        void SetSettings(const SceneSettings& settings);

        // An ordinary entity becomes an instance of the scene, and what it had and had under it is replaced by what the scene
        // has. False for the root, an instance, what is inside one, and a scene that can't be used, which is logged.
        bool MakeInstance(ConstEntity entity, SceneID source);

        // The opposite: what the instance's scene has becomes the scene's own, with the ids it has. False for what is no
        // instance of this scene, and a scene that can't be used, which is logged.
        bool Unpack(ConstEntity instance);
    private:
        // The scene's own entity for one that was given
        [[nodiscard]] Entity Own(ConstEntity entity);

        // The same for one that something is put under, which is invalid if nothing can be
        [[nodiscard]] Entity OwnParent(ConstEntity parent);

        // Records a change of this scene that was just made, if there is a history
        template <typename Change, typename... Args>
        void Record(std::string step, Args&&... args);

        void Write(Entity entity, const TypeInfo& component, AnyValue after, std::string step);

        // Records what the change does to what the entity has besides its inline values, to put either back
        void ChangeContent(Entity entity, const std::function<void()>& change, std::string step);
        std::vector<ConstEntity> RecordCreated(std::span<const Entity> created, const std::string& step);

        Scene& m_scene;
        EditHistory* m_history;
        AssetManager& m_assets;
        Selection& m_selection;
        SceneID m_document;
        std::function<void(Entity entity, const TypeInfo& component)> m_afterWrite;
    };
}
