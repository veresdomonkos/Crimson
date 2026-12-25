# Importing

For someone who adds an importer or changes what one makes: how a file becomes assets, what is cached, and how sub-assets work. What a user sees of it is in [Models, textures and materials](../guide/assets.md).

## Who reads a file

Its extension says so. The first type to claim one has it, and a later one is refused with an error.

- **A data asset** (`.mat`, `.physmat`, `.scene`) is read by its fields, checked, and saved whole to the same file. A `.mat` has its values by property name, in `floats`, `vectors` and `textures`. A vector always has 4 numbers, as only the shader says how many count.
- **An imported asset** is made by an importer: a class whose members are its import settings, declared as its fields. They are stored in the `.meta` and drawn by the Inspector. A new kind of file needs only such a class with `Import(ImportSource&, ImportOutputs&)` and its `Describe`.
- **A file no importer reads** is kept as not imported, and becomes an asset when an importer for it is registered. Taking a type back drops what it made. The same file has the same id when the type is back.

The settings are kept once, on the source's record in the database, equal to the `.meta`. A `Texture` carries what it was imported as, and not its settings.

## Imports and what they read

An import reads its own file and others only through `ImportSource`. Each file read that way is recorded with a hash of what it held, also when it wasn't there, as making it changes the result. When one of them changes, the asset is imported again.

- **An import that fails** is logged once, keeps the last version that imported, and isn't tried again until a file it read changes.
- **What has unsaved edits** is left as it is when its file changes, with a warning.
- **An output of a type the importer didn't declare** is dropped with an error.

**Opening a project imports only what is new or changed.** What a source makes besides its asset has to be known for the Assets panel and for references to it, but nothing is kept in memory. Each import leaves a stamp in the cache: hashes of what it ran with (importer, version, tools, settings) and of every file it read. A source whose stamp holds is left alone. Raise the importer's `Version` when what it makes of the same file and settings changes.

## The import cache

`FindCached` and `StoreCached` keep the bytes an import made, under a key that hashes everything that decides the result: the importer's version and tools, the settings, the source's contents and those of every file the entry was made from.

- **The key has no path of the asset,** so renaming it finds the same entry, switching a setting back does too, and identical copies share one.
- **A changed file is another key,** so a hit is valid as it is.
- **The rows that replace sub-assets are left out of the key,** so extracting a material doesn't work out the mesh again.
- **Only what takes long is cached:** compiled shaders, decoded images, and the geometry of meshes and models. Materials are built on every import, as they hold ids of textures, which the files of the entry don't have. What an import works out later, like compressed textures, belongs here too.
- **The first import of an asset without a stamp** misses for a kind that reads other files, as which files those are comes from the stamp.
- **Files** have a checksummed header and are renamed into place. One that is broken or old is a miss.

The project's entries are in `.crimson/cache/`. The engine's own are in the [user's cache folder](editor.md#files-it-keeps), as every project uses them. Opening a project deletes what no stamp lists once it has gone 30 days without a hit. The engine's cache goes by age alone, when the editor starts.

For shaders, every include is a dependency, and an engine header also depends on the shader's folder not having a file of that name. Annotations aren't in the entry, so a warning about one shows up every time. glslang and SPIRV-Tools can keep their reported versions when their pins move, so **a bump of either needs the `ShaderImporter`'s version raised**.

## Sub-assets

An import makes one main asset and any number of sub-assets, named outputs of the types its importer declared. A sub-asset is part of its import and nothing else: it has no file, and can't be edited, renamed or deleted by itself.

- **Its id** is made from the source's id and its name, so it is the same after every import, in every run. Its path is `<source path>#<name>`, which a file can't have.
- **The `.meta` lists the outputs,** so they are known without importing.
- **A name an import no longer makes** becomes a missing reference, like a deleted file.
- **An import never changes another asset.**

**Rows.** What a model hands out for an output is an import setting, a map declared with `SubAssets`. A missing key is the sub-asset, `null` is none, and a reference is that asset. The sub-asset itself is always there, so a reference to it always means it, and a row never changes a reference elsewhere.

**Extract** copies a sub-asset to a file and sets the row to it. Nothing that refers to the sub-asset is rewritten, and removing the row gives back exactly what was before. It is for types that are saved whole, so for materials only.

**Defaults on assignment.** When the editor gives a mesh renderer its mesh, `MeshDefaults` fills the slots with what the model hands out for each.

- That happens once, when the user chooses, in the same edit as the field. Reading a scene and undo don't do it: a scene with empty slots stays so, as reading would otherwise depend on the import.
- A renderer that has its slots keeps them when a row changes. That is for the scenes that use the model to carry.
- The Create menu's presets set the mesh without it, which is fine as the engine's meshes make no sub-assets.
- With no mesh, the list stays as it is, so clearing the field by mistake loses nothing.

## OBJ

`ObjImporter` makes a mesh, and a material on `S_Lit` for each material of its `.mtl`. The [guide](../guide/assets.md#what-is-read-from-an-mtl) has the table of what becomes what. The `.meta` of each texture a material names is a dependency, also one that isn't there, so adding the texture changes the material. The texture's image isn't, so changing it imports nothing again.

## glTF

`GltfImporter` (cgltf) makes a scene as its main asset, and meshes, materials and textures as its sub-assets.

- **The root is one the importer makes,** at the origin and without a name, also when the file has a single node at the top. A node's transform, like an axis or scale conversion, stays on the node, as an instance's place is its own.
- **Entity ids come from the path of names** that leads to a node. The second sibling of a name has `[2]` after it, the third `[3]`. So the ids are the same on every import, also when an exporter writes the nodes in another order, unless two siblings of the same name change places. What refers to an entity of an instance keeps finding it.
- **Names of outputs** are worked out from the file alone, with one list for all kinds, so that ids don't clash. A name that is taken, or is `default`, gets ` (2)`, ` (3)` and so on.
- **Meshes** keep their vertices in their own space, so one that several nodes use is one asset. Nothing is converted: glTF and the engine are both right-handed with +Y up and counter-clockwise fronts. The UVs aren't flipped, as glTF's start at the top left, like an `.obj`'s after its default flip.
- **Tangents** are the file's, or worked out with MikkTSpace.
- **Shear** can't be held by a transform and is lost. A mirror stays a negative `Scale.x`.
- **An image in the file** is made linear or sRGB by the slots that use it. One used for both makes a second texture, `<name> (linear)`. One that nothing uses makes none. An image that is a file of the project isn't copied, and its settings are its own.
- **`extras.crimson`,** which the Crimson exporter writes, picks a mask shader. Those scale their mask by `Metallic`, `Roughness` and `Color`, which stay at 1, so glTF's factors for the standard slots aren't applied there. The emissive factor is, as the shader's own `EmissiveColor` starts at black.
- **A file is refused,** with an error that names why, if it is cut short, has accessors or indices that point outside their data, or requires an extension that isn't read.
