# Assets

For someone who works on how assets are found, kept, changed, saved and drawn. How a source file becomes an asset is in [Importing](importing.md).

Assets are plain data in memory. **`AssetManager` knows nothing of the GPU,** and `GpuAssets` makes the GPU copies of what is drawn. What changed goes from the first to the second as sets of ids, which each reader takes at its own pace, and nothing is pushed through callbacks.

```mermaid
flowchart TD
    PR[ProjectRuntime] --> TR[TypeRegistry]
    PR --> AM[AssetManager]
    AM --> DB[AssetDatabase]
    AM --> Cache[ImportCache]
    AM --> St["AssetStore of each type"]
    AM -->|types| TR
    GA[GpuAssets] -->|ReadChanges, Find| AM
    GA --> Res[GpuResourceManager]
    SR[SceneRenderer] -->|Get| GA
    Ed[Editor panels] -->|read| AM
    Ed -->|Edit, EditSettings, file operations| AE[AssetEditor]
    AE -->|Patch, PatchSettings, Reimport| AM
```

| Piece | Its one job |
|:------|:------------|
| `AssetDatabase` | which assets exist, where, and of what type, with the missing references and the `.meta` files |
| `AssetStore` | the loaded assets of one type, and the log of what changed in them |
| `ImportCache` | what imports made before |
| `AssetManager` | imports, loads, changes and saves the assets |
| `GpuAssets` | the GPU copy of each shader, texture, material and mesh |

## Ids and references

A file's id is a random GUID in the `.meta` next to it, so `.meta` files belong in version control. A file moved along with its `.meta` keeps its id. Engine assets have no `.meta`: their id is made from their path, so it is the same in every project.

- **A reference to an asset that isn't there** keeps its id and path. It is saved as it was, shows as missing, and works again once the file is back.
- **A reference whose id is absent, unreadable or stale** but whose path finds an asset is repaired when its file is imported.
- **A rename or a move** updates the files that name the path, also scenes that aren't loaded.
- **Every file the manager writes** goes through a temporary file that is then renamed over it, so a write that fails halfway leaves the old one.
- **`AssetDatabase::Version()`** changes when assets are added, removed or renamed, for whatever caches something worked out from what exists.

## Loading

**Only `Load` loads, and drawing never does.** Opening a project finds the assets and imports what is new or changed, without keeping it. Loading an asset also loads everything its fields refer to: opening a scene loads its meshes, their materials and those materials' shaders and textures. Loading one again loads what it refers to since.

`Get(id)` asserts that the asset is there, and `Find(id)` gives null. Both cost a hash lookup, so drawing can ask every frame. A reference is valid until the assets change, so keep the id.

Where the type is known, ids carry it (`TextureID`), so a material's shader can't be given a texture. Only the store is erased. Code that doesn't know the type asks the registry for the types and `StoreFor(type)` for the store.

## Changing an asset

**`Patch(id, fn)` is the one way to change an asset,** in memory only, and `Save(id)` writes the file.

- **`CanPatch(id)` is the one rule** for what can be changed: a data asset of the project that is loaded. An engine asset can't, nor an imported asset or a sub-asset, which are made again from their source.
- **Import settings** are changed with `PatchSettings`. It writes the `.meta` and imports the source again, so nothing of them is ever unsaved. A draft of them is the editor's.
- **The manager doesn't know what is unsaved** or who changes what. The editor's [history](undo.md) does.
- **An open scene** is changed as a `Scene` and not as its asset. `Save(id, asset)` takes what `Scene::WriteTo` made, writes the file and only then stores it, so nothing changes if the write fails.

## Following changes

`ReadChanges<T>()` gives a reader over what a type's store logged. Each `Take()` gives the ids that were added, changed and removed since that reader's last, and the first one gives all there are as added. The store keeps its log only until every reader has passed it.

`ReadImports<T>()` is the same over the imports, also of what isn't loaded. It is for what is made from what an asset imports as, like the thumbnails.

`ReimportChanged` imports again the assets whose files changed, which the editor calls twice a second. `Refresh` finds new and removed files, which the Assets panel does when the editor gets focus.

## Versions of files

What a data asset's file says can change. Its type lists the steps that make an older file the newest version, each a function that changes the JSON:

```cpp
scene.Named("Scene", "Scene").File(".scene").Upgrades({ SceneRotationToQuaternion, SceneEntitiesUnderRoot })
```

- **The newest version is the number of steps + 1,** written as `"version"`. A file without one is version 1. A type without steps doesn't write it.
- **The steps run before anything else looks at the file,** so no other code asks for a version.
- **A file from a newer version is refused** and left as it is, and so is one that a step fails on.
- **An upgraded file is written the next time it is saved.** Opening it doesn't make it unsaved.

To change what the files of a type say:

1. Write the step, and add it at the end of the type's `Upgrades`. The scene's are in `engine/scene/src/scene_upgrades.cpp`.
2. Go by the keys as they are in the version before, and by no registered type, as those will change again and the step won't. Leave a value that isn't what it should be, for reading the file to refuse.
3. Convert the files in the repository, the engine's and the Demo's.
4. Test that an older file is read as what it was.

The clipboard has no version, so entities that an older editor copied may not paste, which is logged. `project.crimson` isn't an asset, and checks its version itself.

## GPU copies

`GpuAssets::Get` only reads, and gives a fallback for what isn't there: no handle for a shader or a texture, the magenta material for a material, an empty mesh for a mesh. `IsMissing(handle)` says whether it was that material.

Each kind is a `GpuCache` with traits that say how one is uploaded, updated and destroyed. A cache follows a source of changes and what it depends on, so the rules for that are written once. The editor's thumbnails, its icons and ImGui's textures are such caches too.

**`Sync()` runs once a frame,** before anything that uses the assets is recorded, in the order the kinds are made from each other:

1. Shaders and textures that changed are made again.
2. Materials follow. One whose shader was replaced is made again. One whose texture was replaced, or that was edited, is updated in place, with the same handle.
3. Meshes are uploaded.
4. What was replaced is destroyed last, in the order materials, meshes, textures, shaders, so nothing refers to what is gone.

An edit never touches the GPU by itself: the panels edit while the UI is built, and the copy changes at the `Sync` after it. An asset that doesn't upload is logged, and tried again when it or something it is made from changes. So deleting a shader that ten materials use gives ten errors, once each.

## Engine assets

The engine's own shaders, materials, meshes and scenes are in the `resources/` folders of the libraries that read them, and all of them are under `engine/` in the database, whatever library they are in. They are read-only.

- **Under an `internal/` folder** is what only the engine uses. The picker and the Assets panel leave it out.
- **A renamed one** can get a line in `kRenamedEngineAssets`. What was saved with the old path or id still finds it, through later renames too, and opening a project writes the new path into its files. [CONTRIBUTING.md](../../CONTRIBUTING.md#engine-assets) says how they are named.
- **The built-in meshes** are made by `tools/generate_primitives.ps1`, so a change goes there and the script is run again.
- **They are in Git LFS,** and CI pulls only the folders it needs. A new `resources/` folder outside of `engine/*/` has to be added there.
