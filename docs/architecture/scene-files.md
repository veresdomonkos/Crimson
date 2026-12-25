# Scene files and instances

For someone who changes what a `.scene` file says, how instances are made, or how entities are copied. What a scene is while it is open is in [Scenes](scenes.md).

## The file

Readable JSON, with the entities nested as in the hierarchy:

```json
{
  "version": 3,
  "environment": { "ambient": [0.05, 0.05, 0.05], "exposure": 2.5, "toneMapper": "gt7" },
  "mainCamera": "13e89c50-ba3f-4a4d-8a9a-2c6fae5a2c75",
  "root": {
    "id": "5b1f41b2-0499-456b-908a-61ea7d055488",
    "children": [
      {
        "id": "832eb400-7f79-4c6e-b137-fb0299430230",
        "name": "Floor",
        "position": [0, -0.5, 0],
        "rotation": [0, 0.7071068, 0, 0.7071068],
        "meshRenderer": { "mesh": "meshes/floor.obj", "materials": ["materials/floor.mat"] }
      },
      { "id": "939c2b44-976e-4d65-abd6-c68fabe85a90", "name": "Crate", "position": [2, 0, 0], "instance": "scenes/crate.scene" }
    ]
  }
}
```

- **A component** is a key of its node, by its type's id, with its fields by their keys. A field that isn't there gets its default. Those that are inline have their fields among the node's own keys. A type's id can't be one of those, nor `id`, `instance` or `children`.
- **A component of an unknown type,** as of a script that isn't loaded, is kept as it was and written back the same.
- **`"active": false`** is written only while the entity is off.
- **A rotation** that isn't of length 1 is made so when it is read, and all zeros are refused.
- **A reference to an asset** is written with its id and its path. By hand, a path alone will do.
- **`mainCamera`** may name a camera inside an instance. An id with no entity is kept, so that undoing a delete makes it work again.

**A file that can't be read opens no scene at all,** so that saving can't write over it. That goes for a newer version and for a value of the wrong JSON type. A key at the top that isn't known is warned about, as saving loses it. One inside a component is lost without a warning.

The entities aren't a value, so the scene is the only asset with an `AssetBody`: five functions that read, write and walk what is under `root`. The clipboard uses the same ones.

**Before version 3** a file had a list of `entities`. Reading one puts them all under a new, empty root, also when there is only one: that one has a transform of its own, which a placed scene has no room for. The new root's id follows from the first entity's, and the ids inside instances follow from it, so how it is made never changes. [Versions of files](assets.md#versions-of-files) says how to add a step.

## Entity ids

An entity has the same id across loads. Entities of a hand-written file that have none get one written into it when it is imported.

- **By hand,** leave ids out or use random ones. Ids that follow a pattern, like 1, 2, 3, can give two entities of instances the same id, which is warned about. Never change a root's id, as references into its instances would then name nothing.
- **Of two with the same id,** as a merge can leave, the first keeps it and the second gets a new one, with a warning.

**Inside an instance** an entity's id is `instance ^ root of its scene ^ id in its file` (`InstancedEntityId`): the ids of its own scene, all moved by one amount.

- So a reference can name one of them, two instances don't share any, and it is the same each time though none of them is saved. The same call turns an id back into the one in the file.
- The root of the other scene is the instance itself. When that root is an instance too, all of them are one entity.
- References are saved with these ids, so **how they are made is part of the file format and never changes**.

**Following references.** An id is meant in the file it is written in. Expanding an instance points the references inside it at the entities of that same instance. The instance's own values (`InlineInFile`) are written in the scene around it, and name entities of that one.

## Instances

There are no prefabs: any scene can be used in another one. An instance **is** the other scene's root, placed here.

- **Its own** are its name, its transform and its active flag, saved with it. A new one starts with the root's transform and flag, and the name of the file.
- **From its scene** come the root's other components and all that is under it, copied when the scene opens (`ExpandSceneInstances`) and marked with `InstancedComponent`. They can't be changed here: `IsOwn` says which component is the entity's own, and `CanAddTo` whether anything can be added. What a file says beyond that is warned about and left out. Overrides are [#20](https://github.com/veresdomonkos/Crimson/issues/20).
- **A scene's root can be an instance.** Then the scene has what the other one has, and nothing can be put in it.
- **A scene that would contain itself** can't be dropped in. One written that way by hand leaves that instance empty.
- **A model's scene** is made by its import, so it is read-only and never opens. Its entities keep their ids across imports, so that overrides can find them later.

**Making a scene of an entity and unpacking an instance are opposites, and neither changes an id.**

- **`MakeScene`** writes the file first, as its id comes from there, and a file that can't be made leaves the open scene as it was. In the file the entity is the root, at position zero and without a name. The instance keeps the name and the transform, so nothing moves. A reference from inside to something outside can't be in the file, so it is empty there and in the instance, with a warning.
- **`Unpack`** goes one level at a time: a nested instance stays one, and an instance of a scene whose root is an instance becomes one of that scene.

## Copying entities

| To | Use |
|:---|:----|
| copy an entity and what is under it, keeping its ids | `CopyEntity`, or `CopyAsRoot` to make it the root of what it is copied to, as opening, writing and undo do |
| make new entities from entities | `scene_fragments::Duplicate`, in memory, each right after its original |
| make new entities from text | `scene_fragments::Write` and `Paste`, the clipboard |
| copy the values of one component | `component_values` |

- **New entities get new ids,** and `RenewIds` is the one place that does it. References between them then point at the copies. One to an entity the scene doesn't have is cleared.
- **An instance is copied without what comes from its scene,** and expanded again.
- **The clipboard has entities in world space,** so pasting under any parent keeps them where they were. Text that isn't a fragment is no error, as the clipboard holds anything. A fragment with an instance of the scene it is pasted in is refused.
- **The root** can be copied, which pastes as an ordinary entity, but not duplicated, as nothing goes next to it.

A new scene is made from `SC_NewScene.scene` with new ids for all of it (`scene_files::New`), so that two new scenes don't share any.
