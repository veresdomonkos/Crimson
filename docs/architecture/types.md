# Types

For someone who adds a component, an asset type or a kind of value, or works on what handles them all: how a type is described once, and what goes by that.

Every component, asset type and importer, and every value that is a field of one, has one `TypeInfo`. **A `const TypeInfo*` is the one runtime identity of a type.** Ids, fields, files, stores and plugins all hold or compare that pointer, and there is no other tag, key or enum for a type. Reading, writing, comparing, searching and drawing all go by it.

## Kinds of value

A value has one of 16 kinds (`ValueKind`), and each thing that is done with values is one `switch` over them. A `switch` that leaves a kind out fails the build, so a new kind can't be forgotten.

| To | Read |
|:---|:-----|
| read a value from JSON, or write one | `value_json.cpp`, and `documents` for a whole file |
| find the assets a value refers to | `ForEachReference`, and `WalkValueReferences` in the JSON of what isn't loaded |
| compare two, or visit what is in one | `Equal` and `ForEachSingle` |
| draw one in the Inspector | `DrawValue` in `component_fields.cpp` |

An enum, an id, a list and a map are each many C++ types, so a `TypeInfo` has the few functions that reach into one (`EnumAccess`, `ListAccess` and so on), and `ObjectOps` to make, copy and assign a whole object.

- **An enum** is saved as its key, which `EnumNames<E>` lists next to it.
- **A rotation** is a quaternion, saved as `[x, y, z, w]`. One that nothing was given is the identity (`GLM_FORCE_CTOR_INIT`). Only the editor has [angles](editor.md#rotations).
- **A `Color`** is linear RGB, and a type of its own so that it isn't taken for a vector.
- **A map** is saved in the order of its keys, also an unordered one, so that a file doesn't change by itself.

## Describing a type

One function next to the type, `Describe`, says what it is, and having one is what marks the type:

```cpp
struct WeaponStats
{
    float Damage = 10.0f;
    TextureID Icon;
};

void Describe(TypeBuilder<WeaponStats>& stats)
{
    stats.Export("damage", &WeaponStats::Damage).Range(0.0f, 500.0f)
        .Export("icon", &WeaponStats::Icon);
}
```

It can then be a member of a component, an asset, a list or another struct, and is saved, drawn, undone and searched for assets with them. What a field is comes from the C++ type of its member, and a member without a `Describe` doesn't compile as a field. A struct is an object of its own in files, and in the Inspector a section, unless its field is `Inline`, as a collider's shape is.

- **One builder for each thing a type can be:** `TypeBuilder` for a value, `ComponentBuilder`, `AssetBuilder` and `ImporterBuilder`, and for the classes of a running scene `BehaviourBuilder`, `ScopeBuilder` and `ClassBuilder`. A type has one of them, and only a value can be a field. A component is on its entity and never inside something else.
- **Declare it right after the type,** in a header that includes the builder. A file that doesn't see it sees an unmarked type.
- **A field's key is what files call it,** so it doesn't change once something was saved with it. The label is made from it.
- **What an object is given** (`Inject`, `Require`) is next to the fields, in `TypeInfo::Needs`, for [what runs the scene](running-a-game.md#what-there-is) to fill in.
- **Hints** (`Label`, `Range`, `Tooltip`, `VisibleIf` and so on) are for the editor. A build without the editor doesn't store them, but the calls are there, so a type is described once.
- **An id is for what a file names by it:** a component, an asset and an importer have one. A value has at most a name, for logs.

## The registry

`TypeOf<T>()` gives a type's `TypeInfo`: made on first use, never freed, and the same in every registry. **The registry is a catalog of what a project lists,** and not the owner of C++ types.

`Retire(type)` takes a type back, as a reloaded script does. Nothing finds it then, and its data in files shows as unknown. A pointer to it stays valid, and registering the same id again revives the same `TypeInfo`. `Version()` changes, which is how the asset manager notices.

A `ProjectRuntime` owns a project's registry and, built from it, its `AssetManager`. Who makes it says which types there are: `RegisterEngineTypes` lists all of the engine's, from a list in each library that has some. A type that is registered later is known to the manager from its next call that loads, imports or looks at the folder.

## Roles

`types` knows nothing of components or assets. It has an empty base, `TypeRole`, and a `TypeInfo` has at most one. The library above derives what only its types have:

| Role | Has |
|:-----|:----|
| `ComponentInfo` (scene) | how an entity gets, changes and loses one, and `Constrain`, which keeps its fields consistent |
| `AssetTypeInfo` (assets) | how its assets are stored and, for one that is saved whole, its extension and how the file is read, checked and [upgraded](assets.md#versions-of-files) |
| `ImporterInfo` (assets) | the extensions it reads, what it makes, and its version |

## Types made at runtime

What a script will define ([#36](https://github.com/veresdomonkos/Crimson/issues/36)) has no C++ type. The registry owns its `TypeInfo`, and `RuntimeStructBuilder` gives it fields, each with a function that finds its value in an object, wherever that is. Whoever makes the type says how an object is made and copied. Everything then goes through the same functions as for a C++ type.

`tests/support/script_types.hpp` does it the way a script engine would, with every value behind a pointer and a list class of its own.

## Pointers that know their type

Code that doesn't know a type holds a pointer that says it. No API of assets, scene or the editor core has a `void*`.

- **`ConstAnyPtr` and `MutAnyPtr`** are a `TypeInfo*` and an address, made only from a pointer to a described type, so they can't be wrong when they are made. A mutable one becomes a const one, never the other way.
- **`TryAs<T>()`** gives null for another type. **`As<T>()`** ends the program for one, in every build.
- **`AnyValue`** owns one value. It keeps what frees the object with it, so it can hold one that a script engine made. The stores, import outputs, the edit history and the Inspector's copies are made of these.
- **Changing something erased goes through a `Patch`,** which hands out a `MutAnyPtr` for the call. A pointer that is kept is a const one.
- **An asset's id is set with `SetAsset`,** which looks up the asset and refuses one of another type.
- **`ErasedAccess`** is the only way to a raw object, for the types library and for what makes types at runtime.

## Names

A name says what it holds:

| Name | Is |
|:-----|:---|
| `Typed...` | carries in its own type what it refers to: `TypedAssetID<T>`, `TypedActionID<K>` |
| `Any...` | erased, and says its type at runtime |
| Id | what files name something by: `AssetID`, `EntityID`, a type's `Id` |
| Key | a name inside one object, as a field's |
| Handle | a renderer's index to a GPU resource |
| Value | data held by value |

`ComponentID<T>` isn't `Typed...`: it doesn't say what type the entity is, but which of its components is meant. `EntityID`, `ActionID` and `CollisionLayerID` are each a `PersistentID<Tag>`, so they share their code and one is never taken for another.

For asking the type of an id: `TryAs<T>(id)` is for one that comes from outside (a picker, a drop, a file) and gives nothing for another type. `As<T>(id)` is for one that is known to be a `T`, and aborts for an asset that isn't.
