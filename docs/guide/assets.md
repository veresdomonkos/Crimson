# Models, textures and materials

For someone who brings models and images into a project: what the import makes, how to change it, and what has to be set by hand.

Put files into the project's `assets/` folder, from outside the editor if you like. They show up when the editor gets focus again, and a file that changes is imported again by itself. Move and rename files in the Assets panel, so that everything that uses them follows. If you do it outside, move the `.meta` file along.

| File | Becomes |
|:-----|:--------|
| `.gltf`, `.glb` | a model: a scene, with its meshes, materials and the textures it holds |
| `.obj` | a mesh, with a material for each one in its `.mtl` |
| images | a texture |
| `.hlsl` | a shader |

**New** in the Assets panel's right-click menu makes a material, a shader, a scene or a physics material.

## Models

Drag a model into the Scene view or the Hierarchy. A glTF model is placed as an instance of its scene, with an entity for each of its nodes. An `.obj` makes one entity with the mesh and its materials.

The arrow on a model's tile shows what the import made. These parts belong to the model and can't be edited, as the next import makes them again. To change one:

- **Extract** in a material's menu copies it to a file of its own. The model uses that file from then on. **Extract All** in the model's menu does it for every material that has none yet.
- **Import Settings** in the model's Inspector have a row for each material, and for a glTF also each mesh and texture: the imported one, none, or an asset you pick. Press **Apply** to keep it. A glTF's instances follow the rows. An entity with an `.obj` keeps the materials it got when the mesh was assigned.

Only materials can be extracted. To change a glTF's entities, place the model in a scene of your own and work with that.

## Textures and sRGB

**sRGB** in a texture's Import Settings is on by default, which is right for colors. Turn it off for maps that hold data: normal, metallic-roughness, occlusion, mask and height. The Inspector warns when such a slot has a texture with it on.

Images inside a `.glb` get the right setting by themselves. Images beside a `.gltf` are ordinary textures of the project, so theirs is yours to set, and the import warns about the wrong ones.

## What is read from an `.mtl`

Each material is made on `S_Lit`. Texture paths are relative to the `.mtl`.

| `.mtl` | Material |
|:-------|:---------|
| `map_Kd` | `ColorMap` |
| `Kd` | `Color`, only without `map_Kd`, as exporters write a gray there that would darken the texture |
| `norm`, else `map_bump`, else `map_Disp` | `NormalMap` |
| `Pr`, else `Ns` | `Roughness`, from `Ns` as `1 - sqrt(Ns / 1000)` |
| `Pm` | `Metallic` |
| `Ke`, `map_Ke` | `EmissiveColor`, `EmissiveMap` |
| `d` between 0 and 1 | transparent, with `d` as the alpha. A `d` of 0 is ignored, as exporters write it for opaque materials. |
| `map_d` | cutout, by the alpha of the color texture |

What `S_Lit` has no slot for, such as `map_Ks`, is logged and left out. When an `.mtl` gains a material, it shows up with the next import.

## What is read from a glTF

- **Materials** are made on `S_Lit`, with glTF's own factors and maps. `MASK` is a cutout, `BLEND` is transparent and `doubleSided` has no culling.
- **Left out:** cameras, lights, animation, skinning (a skinned mesh comes in its bind pose), morph targets, vertex colors, every UV set but the first, texture transforms, every scene but the default one, primitives that aren't lists of triangles and material extensions that there is nothing for, such as clearcoat, transmission and unlit.
- **Refused,** with an error that names it: a file that needs an extension that isn't read, like Draco, meshopt or KTX2.
- **For an exporter of your own:** a material with `extras.crimson` is made on `S_LitMask`, or `S_LitMaskParallax` if it has a height map. It holds the index of the texture for each of `base`, `mask`, `normal`, `emission` and `height`.

## Materials

A material is a shader and the values for what it declares. **Render Mode** says how it is drawn:

| Mode | For |
|:-----|:----|
| Opaque | most things |
| Cutout | leaves, fences and chains: there is nothing where the alpha is under its `AlphaCutoff` |
| Transparent | glass. It is blended, drawn after the rest from the farthest to the nearest. Meshes that cross each other can blend in the wrong order. |

An empty slot draws the default material, and a missing or broken one draws magenta, so that you see it. [Built-in shaders](built-in-shaders.md) helps to pick one.

## Engine content

The **Engine** folder in the Assets panel's tree has the engine's own shaders, materials and meshes. They can be used and not changed, and a search looks through them only from inside it. The meshes are the sizes of Unity's: a cube and a sphere of 1 m, a cylinder and a capsule 2 m tall, a plane of 10 m and a quad of 1 m. A project can't have a folder named `engine` at the top of its assets.
