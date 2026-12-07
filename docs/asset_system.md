# The asset system redesign

This is the plan for [#249](https://github.com/veresdomonkos/Crimson/issues/249) while its slices land. Slice 3 moves what is left of it into [architecture.md](architecture.md) and deletes this page.

## Why

Today `AssetManager` (`asset_manager.hpp`, `asset_manager.cpp`) is the registry, the folder scan, the file operations, the loader and cache, the reference rewriting and the owner of `ComponentRegistry`. It is passed everywhere because nothing smaller exists.

Each format has its own update and fill code, attached through importer overrides and member detection on the type structs: `CompleteAssetType` requires `T::Parse` and `T::Write`, `RegisterType` takes `if constexpr (LoadableAsset<T>)`, and `AssetStore::ReadData` takes `if constexpr` on `NoAssetData`. Importers parse and load their dependencies through `ImportContext::Assets`, a mutable `AssetManager&`, so the loader, the importers and the formats form a cycle.

## The pieces

```mermaid
flowchart TD
    AM[AssetManager] --> DB[AssetDatabase]
    AM --> CR[ComponentRegistry]
    AM --> Fm[Formats]
    AM --> L[AssetLoader]
    CR --> DB
    Fm --> CR
    Fm --> Ref[Reference operations]
    Ref --> DB
    L --> Fm
    L --> DB
    L --> Res[GpuResourceManager]
```

| Piece | Its one job | Owns | Depends on |
|:------|:------------|:-----|:-----------|
| `AssetDatabase` (`asset_database.hpp`) | which assets exist, where, and of what type | records (`AssetInfo`, embedded file), the path index, file types (extension to type and default import settings), engine renames, missing references, `.meta` files, the version of what exists | `asset_id`, `asset_types`, `meta_file`, engine resources. Nothing else in the asset system. |
| `ComponentRegistry` (as now, in `scene/`) | the kinds of components scene files know | component types | `const AssetDatabase&` (typing ids in `Set`) |
| Formats (`asset_format.hpp`, one class per file type) | what a file of the type says: parse, write, walk its references, a new file's contents | nothing beyond their own settings (the scene format holds `const ComponentRegistry&`) | `const AssetDatabase&` to resolve and write references |
| Reference operations (`asset_references.hpp`, from `asset_ref`) | read, update after a move, and fill missing guids, generically over a format's walk | nothing | database, the walk interface |
| `AssetLoader` (`asset_loader.hpp`) | lazy loading, GPU resources, data in use and edits, use tracking, hot reload | importers, stores, import caches | `const AssetDatabase&`, formats, `GpuResourceManager` |
| `AssetManager` (facade) | owns the pieces in dependency order and runs what spans them: register a type, refresh, create, rename, delete, save, reimport | the pieces | all of the above |

### Dependency direction

`AssetDatabase`, then `ComponentRegistry`, then formats and reference operations, then `AssetLoader` and importers, then `AssetManager`, then the engine's scene code and the editor. Nothing points back.

Callers take the smallest piece that does what they need: `const AssetDatabase&` to look up, `AssetLoader&` to load (it hands out its `const AssetDatabase&`), and `AssetManager&` only to change files. `AssetManager` keeps no lookup or load method of its own.

### The database

It knows no formats and loads nothing. It is told the file types (`AddFileType(type, extensions, default settings)`) by the facade when a type registers.

- **Scan:** `Scan()` registers new files, and follows files moved along with their meta, which keeps ids across moves made while nothing runs. It reports `AssetScan{ Gone, Moved }` without removing anything, because the loader must read what the users of a removed asset say while it is still known.
- **Remove:** `Remove(ids)` forgets them, and remembers each as a missing reference with its path and type, so it works again when the file comes back.
- **File operations:** it owns the operations on asset files and their metas (`CreateFile`, `Rename`, `DeleteFile`, `WriteFile`, `SetSettings`), and refuses all of them for the read-only engine files.
- **Typed ids:** it makes them (`As<T>`, `Find<T>`), as `TypedAssetID`'s friend.

Remembering a missing reference stays `const`, with a `mutable` table, as reading a file is a read of the project.

### Formats

One object per file type, registered with the type. `AssetFormat` gives:
- `Type()`, `Extensions()` and `DefaultSettings()`
- `NewFile(const AssetDatabase&)`, the contents of a new file
- `References()`, which returns the format's `ReferenceWalk`, or null for files that name no assets (textures, shaders, meshes)

`ReferenceWalk` is the only place that knows where a format's references are:
- `Walk(nlohmann::ordered_json& file, const RefVisitor&)` visits each reference with the type it is expected to be and where it is
- `Dump(const ordered_json&)` writes the file out (scenes keep number lists on one line)
- `FillIds(ordered_json&)` adds the ids besides references that a file needs (scene entity ids)

`DataFormat<Data>` is an `AssetFormat` and a `ReferenceWalk` that adds `FromJson(const ordered_json&, const ResolvedRefs&, name)` and `ToJson(const Data&, const AssetDatabase&)`.

The generic operations live in `asset_references.hpp`:

| Operation | What it does |
|:----------|:-------------|
| read | `ResolveReferences` walks once and resolves every reference to an id, remembering the missing ones. `FromJson` then takes the ids by where they sit. |
| update | `UpdateMovedReferences(walk, text, moved, db)` points the references to moved assets at where they are now |
| fill | `FillMissingIds(walk, text, db, name)` calls `FillIds`, then `AddMissingGuid` on each reference |
| data | `ParseData` and `WriteData` |

Reading the text of an asset whose file lacks ids writes them in first. That is a const operation on the database, as `ReadSource` is today: it changes the file, not what the database knows. `project.crimson` keeps using the reference primitives (`ReadAssetRef`, `WriteAssetRef`) on the database.

No format has its own update or fill code, and nothing is hooked up by member detection. A type registers with its format object, and the overload taken (`DataFormat<Data>` or plain `AssetFormat`) says whether it has data.

### Loader and importers

`AssetLoader` owns one importer and one store per loadable type, in registration order, and the import caches. Importers only make GPU things:
- `AssetImporter<T>` loads from the file (`Load(source, ctx)`, `Unload`), for textures, shaders and meshes.
- `DataImporter<T>` makes the asset from parsed data (`Uses(const Data&)`, `Create`, `Update(from, to)`, `UpdateUse(loaded, data, used)`, `Unload`), for materials.

The loader parses the data through the format and loads everything `Uses` names before it calls the importer, so an importer never loads or parses. `ImportContext` becomes `{ GpuResourceManager&, ImportCache&, const AssetDatabase&, const AssetLoader&, Dependencies }`, with no `AssetManager`. The loader it holds finds what is loaded and never loads.

Hot reload, `Apply` with in-place updates, users updated before the old version is freed, and failures that keep the last working version stay as they are, moved from the facade into the loader.

### What stays the same

- guids and paths, and the `.meta` format
- files moved while nothing runs keep their ids, and references are repaired the first time a file is read
- read-only engine files and `kRenamedEngineAssets`
- missing assets that come back
- hot reload, and editor edits through `GetData` and `Apply`
- the `.mat`, `.scene` and `project.crimson` files on disk, byte for byte

## Slices

Each is its own pull request, with the build and the tests green and the behavior unchanged.

1. **Database.** This page, and `AssetDatabase` out of `AssetManager`. The reference primitives, `project_settings`, the slot material lookups, `ComponentRegistry` and every lookup caller in the engine, the editor and the tests use the database. `*_data::Parse` and `Write` and the importers still take `AssetManager`, as they also need `Components()` or loading, which slices 2 and 3 remove.
2. **Formats.** `AssetFormat`, `ReferenceWalk`, `DataFormat<Data>`, an `AssetFormats` registry owned by the facade, and the five formats. The reference walks of materials and scenes move into `MaterialFormat` and `SceneFormat`. `material_data` and `scene_data` lose `Parse`, `Write`, `UpdateReferences`, `AddMissingIds` and `AddMissingGuids` (`scene_data::GiveNewIds` stays). Importers lose `Extensions`, `DefaultSettings`, `NewFile`, `UpdateReferences` and `AddMissingIds`. The type structs lose `Parse` and `Write`, and `CompleteAssetType` checks only `Name` and `Uses`.
3. **Loader and facade.** `AssetLoader`, `DataImporter<T>`, the new `ImportContext`, and `AssetStore` without the `if constexpr` in `ReadData`. What loads (the scene renderer, scenes, the serializer, thumbnails, `.mtl` materials, `ComponentType::Items`, `AssignAsset`) takes `AssetLoader&`. `AssetManager` keeps only `RegisterType`, `Types`, the piece accessors, `Refresh`, `Create`, `Rename`, `Delete`, `Save` and `Reimport`. `Version()` splits into the database's (what exists, which the renderer, the Assets panel and the session watch) and the loader's (reloads). [architecture.md](architecture.md) describes the system, and this page is deleted.
