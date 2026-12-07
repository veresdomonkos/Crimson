# The asset system redesign

This is the plan for [#249](https://github.com/veresdomonkos/Crimson/issues/249) while its slices land. Slice 4 moves what is left of it into [architecture.md](architecture.md) and deletes this page.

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
    AM --> Ref[Reference operations]
    CR --> DB
    Fm --> CR
    Ref --> Fm
    Ref --> DB
    L --> Fm
    L --> DB
    L --> Ref
    L --> Res[GpuResourceManager]
```

| Piece | Its one job | Owns | Depends on |
|:------|:------------|:-----|:-----------|
| `AssetDatabase` (`asset_database.hpp`) | which assets exist, where, and of what type | records (`AssetInfo`, embedded file), the path index, file types (extension to type and default import settings), engine renames, missing references, `.meta` files, the version of what exists | `asset_id`, `asset_types`, `meta_file`, engine resources. Nothing else in the asset system. |
| `ComponentRegistry` (as now, in `scene/`) | the kinds of components scene files know | component types | `const AssetDatabase&` (typing ids in `Set`) |
| `AssetFormats` (`asset_formats.hpp`) and one format per file type (`formats/`) | what a file of the type says: its JSON, where its references are, a new file's contents | the formats, which the facade owns in `AssetFormats`. Each has nothing beyond its own settings (the scene format holds `const ComponentRegistry&`). | nothing of the asset system: a format reads ids from the references that were resolved for it, and writes ids alone. It includes nothing from the database: `asset_format.hpp` holds `RefVisitor`, `ResolvedRefs` and `Bare`, and needs only `asset_id.hpp`. |
| Reference operations (`asset_references.hpp`, from `asset_ref`) | resolve references to ids and expand ids back to references, update after a move, fill missing guids, and parse and write a data format's text, generically over a format's walk | nothing | the database and the walk interface (`asset_format.hpp`) |
| `AssetLoader` (`asset_loader.hpp`) | lazy loading, GPU resources, data in use and edits, use tracking, hot reload | importers and their stores, the import cache | `const AssetDatabase&`, formats, reference operations, `GpuResourceManager` |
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

One object per file type, registered with the type. `AssetFormats` (`asset_formats.hpp`) holds them by type, owned by the facade, and `Of<T>()` gives the `DataFormat` of a type that has data. `AssetFormat` gives:
- `Extensions()` and `DefaultSettings()`. It has no `Type()`, as the registry knows the type from the registration.
- `NewFileTemplate()` and `NewFile(templateFile, refs)`, the contents of a new file. A type that is made from a template asset (a scene) names it in `NewFileTemplate()`, which is empty for the others. The format doesn't read it, as it knows no sources: the facade does, resolves its references with `Resolve`, and passes the JSON and the `ResolvedRefs`, so a new scene keeps the template's references. A reference in a new file may be bare (what `ToJson` writes) or only a path (a material's shader), for the facade to complete it with `Expand` and then `FillMissing`.
- `References()`, which returns the format's `ReferenceWalk`, or null for files that name no assets

`FileFormat` (`formats/file_format.hpp`) is a plain description for files that name no assets and hold no data (textures, shaders, meshes): `Extensions`, `DefaultSettings` and, if the type can make one, `NewFile`. It is written with designated initializers, and named next to its importer: `kTextureFormat`, `kMeshFormat` and `kShaderFormat`. `MakeAssetFormat` turns one into an `AssetFormat`, which `RegisterType` does.

`ReferenceWalk` is the only place that knows where a format's references are:
- `Walk(nlohmann::ordered_json& file, const RefVisitor&)` visits each reference with the type it is expected to be and where it is. `RefVisitor` is `bool(ordered_json& ref, AssetType expected, std::string_view place)`, and `place` is empty, or where in the file the reference is (a texture's slot), for messages. The visitor returns whether it changed the reference, and `Walk` whether any did.
- `Dump(const ordered_json&)` writes the file out (scenes keep number lists on one line)
- `FillIds(ordered_json&)` adds the ids besides references that a file needs (scene entity ids)

`DataFormat<Data>` is an `AssetFormat` and a `ReferenceWalk` that adds `FromJson(const ordered_json&, const ResolvedRefs&, name)` and `ToJson(const Data&)`. A format knows no database. `FromJson` takes every reference as the id it was resolved to, and `ToJson` writes each reference as an id alone (`asset_references::Bare`). What turns references into ids and back is the same for every format, over its walk, and happens around it:
- `Parse` reads the JSON object, `Resolve`s every reference through the walk into a `ResolvedRefs`, and gives both to `FromJson`. `ResolvedRefs` holds no database: it remembers the type each reference was expected to be, and makes the `TypedAssetID` itself (`At<T>(ref)`), as `TypedAssetID`'s friend.
- `Write` takes what `ToJson` gives, `Expand`s each bare reference through the walk into `{ "guid", "path" }` with the path the database knows, and dumps it through the walk's `Dump`.

A format and the database meet only in the reference operations:
- The loader's `Read<T>(id)`, `Parse<T>(text, name)` and `Write<T>(data)` call `ParseData` and `WriteData`. Callers use these, not `Formats().Of<T>()`. `Parse` and `Write` are for text from elsewhere, such as a recovery copy, or that goes elsewhere.
- The facade's new files and moves call `Resolve`, `Expand`, `FillMissing` and `UpdateMoved`.
- The facade keeps `Save<T>` and `Create<T>(path, data)`, which write through the loader's `Write<T>`.
- `ResolvedRefs` is filled only by `Resolve`, its friend. `Add` is private, so nothing else can make a mistyped id.

The formats are `MaterialFormat` and `SceneFormat`, and the data (`MaterialData`, `SceneData`) stays a plain struct.

The generic operations live in `asset_references.hpp`, which includes the walk interface and the database. `ParseData` and `WriteData`, over a `DataFormat`, are there too:

| Operation | What it does |
|:----------|:-------------|
| `Resolve(walk, file, db, name)` | walks once and reads every reference, remembering the missing ones. `ResolvedRefs` then gives each by where it is in the file (`At(ref)`, `At<T>(ref)`), so the JSON must not change in between. It holds no database. |
| `UpdateMoved(walk, text, moved, db)` | points the references to moved assets at where they are now |
| `FillMissing(walk, text, db, name)` | calls `FillIds`, then adds the guid to each reference found by path |
| `Expand(walk, file, db)` | writes each reference `ToJson` left as an id alone (`Bare(id)`) as `{ "guid", "path" }`, with the guid first as files always had it |
| `Read(db, ref, type, context)`, `Write(db, id)` | one reference. `Read` is the primitive under `Resolve`, and `project.crimson` uses it. |

Reading the text of an asset whose file lacks ids writes them in first. That is a const operation on the database, as `ReadSource` is today: it changes the file, not what the database knows.

No format has its own update or fill code, and nothing is hooked up by member detection. `RegisterType<T, Importer>(Format)` is for types that load, and `RegisterType<T>(Format)` for types that don't, with no importer (`requires LoadableAsset<T>` and its negation tell them apart). The format is given by value, and the facade owns it: a `FileFormat` description (only for a type with no data) or a format class. The `FormatFor<T>` constraint checks that a type with data registers a `DataFormat` of its `Data`, and `AssetFormats::Of<T>()` relies on that. `ImporterFor<T>` requires a `DataImporter<T>` for a type with data and an `AssetImporter<T>` for one without.

### Loader and importers

`AssetLoader` owns one importer and one store per loadable type, in registration order, and the import cache. Importers only make GPU things:
- `AssetImporter<T>` is `Load(source, ctx)` and `Unload`, for types with no data: textures, shaders and meshes.
- `DataImporter<T>` is `Uses(const Data&)`, `Create(data, source, ctx)`, `Update(loaded, from, to, ctx)`, `UpdateUse(loaded, data, used, ctx)` and `Unload`, for materials. It never loads or parses.
- The stores are `FileStore<T>` and `DataStore<T>` over `AssetStore<T>`, which holds the slots and the bookkeeping. `FileStore` runs an `AssetImporter`, and `DataStore` a `DataImporter`.
- `ImporterFor<Importer, T>` picks which of the two a type registers, so `RegisterType` checks it at compile time.

The loader reads the data through the format, loads everything `Uses` names, then calls `Create`. A loaded data asset keeps the `Data` it was made from, so removing an asset needs no read of what its users say first: they still hold the path references of the data they were made with.

`ImportContext` is `{ GpuResourceManager&, ImportCache&, const AssetDatabase&, const AssetLoader&, Dependencies }`, with no `AssetManager`. `Find<T>` is const and never loads, so an importer can find what the loader loaded for it, and can't load.

Hot reload, `Apply` with in-place updates, users updated before the old version is freed, and failures that keep the last working version stay as they are, moved from the facade into the loader. `ReloadChanged` looks only at the slots that were tried, so it does no work for assets that were never loaded.

### What stays the same

- guids and paths, and the `.meta` format (plus an optional `companions` list)
- files moved while nothing runs keep their ids, and references are repaired the first time a file is read
- read-only engine files and `kRenamedEngineAssets`
- missing assets that come back
- hot reload, and editor edits through `GetData` and `Apply`
- the `.mat`, `.scene` and `project.crimson` files on disk, byte for byte

## Companion assets and defaults

This is the design of slice 4, which replaces the slot materials.

### Why

Today an empty renderer slot falls back to `materials/<slot>.mat` next to the mesh (`slot_materials::ForEmptySlot`), found by path at every draw and cached per mesh against `Version()`. The files come from a manual Assets panel command (**Create Materials from .mtl**). The model users have is different: importing an `.obj` with an `.mtl` makes its `.mat` files, and setting a mesh on a renderer fills its material list once with that mesh's materials. Other types will want the same two things, so it is one mechanism with two halves: an import makes companion assets, and assigning an asset to a field sets defaults.

### Companions (import side)

`AssetImporterBase::Companions(const AssetSource&, CompanionContext&)` returns `std::vector<CompanionFile>`, with `CompanionFile{ std::string Name; AssetType Type; std::string Path; std::string Contents; }`, plus the import settings it needs on assets it uses (a normal map's sRGB off).
- It is the importer's job, as making companions is part of importing.
- The facade runs it outside any load: after a scan registers new files (`AssetScan` gains `Added`) and after `Reimport`.
- `CompanionContext{ const AssetDatabase&, const AssetFormats&, AssetLoader& }`. The `.mtl` materials are written through the material format and skip values at `S_Lit`'s defaults, which needs the shader loaded.
- Mesh companions are named after the slot (the `.mtl` material name). They go to `materials/<slot>.mat` next to the `.obj`, made by `MaterialFromMtl` as today.

### Where they are recorded

A new optional top-level `"companions": [ { "name": ..., "guid": ... } ]` in the source's `.meta`, as `AssetInfo::Companions`, written by `AssetDatabase::SetCompanions`.
- It is not in `settings`, so editing import settings can't drop it.
- Older metas read as "never made". The `.meta` change only adds a key.

### Reimport rules

- A name already recorded is never made again, so a deleted `.mat` stays deleted and an edited one is never overwritten. A new name (the `.mtl` gained a material) is made.
- A file already at a companion's path is adopted, not overwritten. This also links the `materials/<slot>.mat` files that projects made with the old command.
- Companions are linked by guid, so they can be moved and renamed freely.

### Defaults on assignment (component side)

`FieldInfo::Assigned` is a `std::function<void(void* component, AssetLoader&)>`, set with a builder option `.Assigned`.
- It runs when the editor gives an `Asset` field another asset: `AssignAsset` (drop on an entity, spawn from an asset) and `DrawComponentFields` (an Inspector pick).
- It does not run when a scene is read, on undo or redo, or in `WriteComponent`, so it sets defaults once.
- The mesh renderer's hook sizes `MaterialAssets` to the mesh's slots and sets each slot to the mesh's companion of that name that exists as a material, else empty. Hand-picked materials are replaced. The editor records the entity before the edit, so this is undoable.
- A deleted companion leaves its slot empty.

### What a slot draws

The chosen material. An empty slot draws `M_Default`. A missing material, or one that fails to load, draws `M_Missing` (magenta). There is no other fallback.

Existing scenes with empty slots get no fill on read. Filling would be the fallback under another name, and reading must not depend on companions. Such slots draw `M_Default` until the mesh is assigned again. The repo's sample scene sets every slot.

### What it simplifies

- `slot_materials.hpp/.cpp` goes (`Find`, `ForEmptySlot`, `Create`, `SlotMaterials`, the path convention as a lookup, `IsObj`). `DefaultMaterial` and `MissingMaterial` move next to `MaterialAsset` as `engine_materials::Default` and `Missing`.
- In `SceneRenderer`, `m_emptySlotMaterials`, `EmptySlotMaterials` and the `Version()` watch (`m_cachedVersion`) go. Both ids are engine files, resolved once.
- The per-slot lookups in the `MaterialSlots` items go: `Empty` is `M_Default`.
- The Assets panel's **Create Materials from .mtl**, its deferred reimport, and `slot_materials::Create` needing `AssetManager&` between frames go. Refresh and Reimport already run between frames.

## Slices

All slices land as commits on `refactor/asset-system-redesign` under #249. Each slice leaves the build and the tests green. One pull request is opened after slice 4, not one per slice.

1. **Database.** This page, and `AssetDatabase` out of `AssetManager`. The reference primitives, `project_settings`, the slot material lookups, `ComponentRegistry` and every lookup caller in the engine, the editor and the tests use the database. `*_data::Parse` and `Write` and the importers still take `AssetManager`, as they also need `Components()` or loading, which slices 2 and 3 remove.
2. **Formats.** `AssetFormat`, `ReferenceWalk`, `DataFormat<Data>`, an `AssetFormats` registry owned by the facade, `FileFormat`, `MaterialFormat` and `SceneFormat`. The reference walks of materials and scenes move into `MaterialFormat` and `SceneFormat`. `material_data` goes, and `scene_data` loses `Parse`, `Write`, `UpdateReferences`, `AddMissingIds` and `AddMissingGuids` (`scene_data::GiveNewIds` stays). Importers lose `Extensions`, `DefaultSettings`, `NewFile`, `UpdateReferences` and `AddMissingIds`, and `SceneImporter` is removed, as nothing would be left in it. The type structs lose `Parse` and `Write`, `CompleteAssetType` checks only `Name`, `Data` and `Uses`, and `ImporterFor` requires `AssetImporter<T>`.
3. **Loader and facade.** `AssetLoader`, `DataImporter<T>`, the new `ImportContext`, and `AssetStore` without the `if constexpr` in `ReadData`. What loads (the scene renderer, scenes, `.mtl` materials, `ComponentType::Items`, `AssignAsset`) takes `AssetLoader&`. The serializer takes `const ComponentRegistry&` to capture and apply, and also `const AssetLoader&` to instance scenes, as that reads scene files. Thumbnails take `const AssetDatabase&`, as a texture's bytes need nothing more. `AssetManager` keeps only `RegisterType`, `Types`, the piece accessors, `Refresh`, `Create`, `Rename`, `Delete`, `Save` and `Reimport`. `Version()` stays only on the database (what exists, which the renderer, the Assets panel and the session watch). Nothing watches reloads, so the loader has no counter.
4. **Companion assets.** The mechanism above, in place of the slot materials. [architecture.md](architecture.md) describes the whole system, and this page is deleted.
