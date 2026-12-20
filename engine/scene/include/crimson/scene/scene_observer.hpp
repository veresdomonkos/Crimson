#pragma once

namespace crimson
{
    class Entity;
    struct TypeInfo;

    // What the scene tells about its writes, for whoever keeps them (the editor's undo). Each is called before the write
    // through the public API, so the observer can read the old state, and after a creation, which has none to read. It is never
    // called for the writes that go through SceneInternal. Undo writes through the same API, so an observer that applies
    // changes itself ignores what it is told while it does. It reads what it is told about and doesn't write to the scene.
    class SceneObserver
    {
    public:
        virtual ~SceneObserver() = default;

        // A registered component is about to be patched, added, removed or copied onto
        virtual void BeforeComponentWrite(Entity entity, const TypeInfo& component) = 0;

        // The entity's parent or its place among its siblings is about to change
        virtual void BeforePlaceWrite(Entity entity) = 0;

        virtual void AfterCreate(Entity entity) = 0;

        // The entity and what is under it, still alive
        virtual void BeforeDestroy(Entity entity) = 0;

        virtual void BeforeSettingsWrite() = 0;
    };
}
