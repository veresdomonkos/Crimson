# Scenes

For someone who works with entities and components: what a scene is while it is open, how it is read and written, and what is worked out from it. What the file says and how instances work is in [Scene files and instances](scene-files.md).

## Two things called a scene

- **`SceneAsset`** is what a `.scene` file holds: its settings and the entities it has itself, and nothing of what its instances bring. It is an asset like any other. While a scene is open, only saving changes it.
- **`Scene`** is the live one, with its settings and its `SceneEntities`: the hierarchy and a private [EnTT](https://github.com/skypjack/entt) registry. The editor edits it, the renderer draws it, and play mode copies it.

Data crosses only when a scene is opened, reverted or reloaded (`Scene::Open`, which expands the instances), and when it is saved (`Scene::WriteTo`).

**A scene has exactly one entity at the top, its root.** It can't be destroyed, moved or have another next to it. Otherwise it is an entity like any other, and moving it moves the whole scene. That is what lets a scene be placed in another one as one entity.

```cpp
Entity parent = scene.CreateEntity("Lights"); // under the root
Entity light = scene.CreateEntity("Sun", parent);
light.Emplace<LightComponent>();
light.Patch<TransformComponent>([](TransformComponent& value) { value.Position = { 0.0f, 8.0f, 0.0f }; });

scene.SetParent(light, scene.GetRoot()); // it stays where it is in the world

const Scene& shown = scene;
ConstEntity sun = shown.FindEntity(light.Get<IdComponent>().Id); // has no Patch, Emplace or Remove
```

Every entity has an id, a transform and a relationship (its parent and ordered children), which can't be added or removed. A name is optional: the editor gives every entity it makes one, and one that a game spawns may have none. Meshes and renderers share a component, as there is only one kind of renderer so far.

## Reading and writing

**They are different calls, and the registry is private.** Reads give a `const` component. It is changed only through `Patch`, `Emplace` and `Remove`, the hierarchy only through `SetParent`, `SetSiblingIndex` and `Move`, and the settings through `SetSettings`. One known only by its `TypeInfo` goes the same way.

- **A `const Scene&` gives only `ConstEntity`,** which has no writes. An `Entity` turns into one by itself, never the other way. A parameter that only says which entity is meant is a `ConstEntity`.
- **Who hears of a write** is only the [world transforms](#world-transforms), and whoever follows the component (`SceneEntities::Follow`), which is what runs the scene. That also takes part in what goes (`SceneRunner`). So a game pays nothing for undo, and an edited scene nothing for a game. The editor makes its changes through [`SceneEditor`](undo.md), which records them.
- **What the engine writes about a scene itself,** like which entities came from an instance, goes through `SceneInternal`, whose header is private to the library.
- **A preview that shouldn't touch the scene** is a live copy of it, as play mode is.

## Components

A component is a struct with a [`Describe`](types.md#describing-a-type), registered by the library it is in, as in `scene_types.cpp`:

```cpp
void Describe(ComponentBuilder<LightComponent>& light)
{
    light.Named("light", "Light")
        .Icon("sun")
        .Description("A sun, a lamp or a spot")
        .Export("type", &LightComponent::Type)
        .Export("range", &LightComponent::Range).Range(0.01f, 10000.0f).Speed(0.05f).VisibleIf(hasRange)
        .Preset("Light", "Point", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Point; });
}
```

That is all a new one needs. It is saved, copied, undone, searched for assets, drawn in the Inspector and offered in the menus and in Add Component from it, under **Engine** there. `ComponentBuilder` has a comment for each thing it can say. Two of them are easy to miss:

- `InlineInFile` and `InlineFlag` put a component among the keys of its node in the [file](scene-files.md#the-file), as the transform and the inactive tag are.
- `SpawnsFrom` and `DropTarget`, after a field with an asset, say what dropping such an asset in the Scene view does.

Id, Relationship, Scene Instance and Instanced have no `Describe` and no public write, as they are part of what a node is and not something to author.

**Classes with code,** the behaviours and scopes, are components too, whose pools own objects ([Running a game](running-a-game.md#what-there-is)). What they have besides their exported fields is of the running scene, and no copy or file has it.

**The engine's own runtime state never lives in a scene or an asset,** such as a physics body or a script's VM. Whatever runs the scene owns it and follows the components.

## Naming another entity

A field that names any entity is an `EntityID`. One that needs a component of it is a `ComponentID<T>`:

```cpp
struct HealthBarComponent
{
    ComponentID<HealthComponent> Shows; // an entity's Health
};

// Looked up each time it is used, as components move in memory
if (const Entity shown = scene.FindEntity(bar.Shows))
    shown.Patch<HealthComponent>([](HealthComponent& health) { health.Current -= 1; });
```

- It is only the entity's id, also in the file. `FindEntity` gives an invalid entity while the entity or the component is gone. Nothing is logged and the id is kept, so it works again once an undo brings it back.
- It turns into an `EntityID` by itself, and back only when that is written out.
- A header only has to declare the component it names, so two can name each other.

## World transforms

Where an entity is in the world, and whether it is off because of one above it, follow from the transforms, the hierarchy and the inactive tags. They are components of their own (`WorldTransformComponent`, `InactiveInHierarchyComponent`), read like any other and **always current**. There is no update to call.

- **A change only notes the entity,** in a set that EnTT fills. **The first read updates** what was noted and what is under it, each once however often it changed. It costs one check when nothing changed.
- **Make a `View` where it is looped over.** It is current when it is made. The loop may patch components, but after that it reads world transforms with `Get`.
- **Read before a `Patch`, not in its callback.** The change is announced after the callback.
- **Only the scene writes them.** They have no `Describe`, so files, copies and the Inspector never see them.
- **`ToLocal(entity, world)`** gives the transform that puts an entity at a world matrix, which the caller then writes like any other. To place several where one is under another, write the parents first.
- **Threads:** only the thread that made the entities may update them, which Debug builds check. Others may read a scene that nothing changes meanwhile, once that thread has read a world transform after the last change.

## Cameras

A camera and a light look along the -Z axis of their entity. `ComputeCameraView` leaves the entity's scale out.

`FindMainCamera` gives the one that the scene's settings name while it is there and active, otherwise the first active one in hierarchy order, otherwise none.
