# Built-in shaders

For someone who picks a shader for a material, or tunes one: what each does and what its properties mean. [Writing shaders](shaders.md) is about making one.

| For | Shader | Material to start from |
|:----|:-------|:-----------------------|
| most things, and glTF textures | `S_Lit` | `M_Default` |
| textures packed into one mask map | `S_LitMask` | `M_LitMask` |
| a surface with depth, such as bricks | `S_LitMaskParallax` | |
| a mesh without good UVs, such as rocks and blockouts | `S_LitMaskTriplanar`, `S_LitMaskBiplanar` | |
| skin, cloth, or matching a reference | `S_LitCallisto`, `S_LitMaskCallisto` | `M_LitCallisto`, `M_LitMaskCallisto` |
| no lighting | `S_Unlit` | `M_Unlit` |
| finding wrong normals or UVs | `S_DebugNormals`, `S_DebugUV` | `M_DebugNormals`, `M_DebugUV` |

Where there is no material, make one and pick the shader in it. The shaders and materials show under the **Engine** root once **Show Engine Content** is on. Every one works as Opaque, Cutout or Transparent, with any cull mode. Changing one means rebuilding the editor.

## S_Lit

The default lit shader: metallic-roughness PBR with a Cook-Torrance GGX specular and Burley's diffuse, with the same material slots as glTF. Unlike Lambert's, Burley's diffuse depends on roughness: a rough surface looks flatter and brighter at grazing angles, and a smooth one darker there. It is normalized as in Frostbite, so a rough surface doesn't reflect more light than it receives. It has nothing to tune.

| Property | Default | |
|:---------|:--------|:--|
| `Color` | white | linear, multiplied with `ColorMap` |
| `Metallic`, `Roughness` | 0, 0.5 | multiplied with `MetallicRoughnessMap` (blue and green), as in glTF |
| `NormalStrength` | 1 | scales `NormalMap`, with green pointing up in the image (the OpenGL convention, which glTF uses too) |
| `OcclusionStrength` | 1 | how much `OcclusionMap` (red) darkens ambient light |
| `EmissiveColor`, `EmissiveStrength` | black, 1 | linear, multiplied with `EmissiveMap` |
| `AlphaCutoff` | 0.5 | for a cutout material, where the alpha of `Color` times `ColorMap` is under it there is nothing |
| `Tiling` | 1, 1 | multiplies the UVs, to repeat the textures |

Normal maps use the mesh's tangents, which the importer works out with MikkTSpace, the same way Blender, Substance and other baking tools do, so baked normal maps match. A mesh without UVs has no tangents to go by and stays flat.

## The other lit shaders

These share `S_Lit`'s lighting, `Color`, `NormalStrength`, `OcclusionStrength`, `EmissiveColor`, `EmissiveStrength` and `AlphaCutoff`, and use the same slots for `ColorMap`, `NormalMap` and `EmissiveMap`.

- **`S_LitMask`** (`M_LitMask`) takes its metallic, occlusion and roughness from one `MaskMap`, packed like Unity HDRP's mask map but with roughness, not smoothness, in alpha: red is metallic, green is occlusion and alpha is roughness. `Metallic` and `Roughness` default to 1 and scale what the mask holds, so without a mask map it is a fully rough metal. It has no `MetallicRoughnessMap` or `OcclusionMap`. Turn sRGB off on `NormalMap` and `MaskMap`.
- **`S_LitMaskParallax`** is `S_LitMask` with parallax occlusion mapping. `HeightMap` (white is the top, sRGB off) is marched along the view ray, so the surface looks sunken where it is dark. `ParallaxHeightStrength` is how deep, and `ParallaxSteps` is the most steps the march takes. The shadows and the selection outline use the flat surface.
- **`S_LitMaskTriplanar` and `S_LitMaskBiplanar`** are `S_LitMask` with its maps projected along the object's axes instead of read at its UVs, for meshes without good UVs. They project in the object's own space, so the texture moves and stretches with the object. `ProjectionTiling` is how many times a map repeats per unit, and `TriplanarSharpness` or `BiplanarSharpness` is how narrow the blends between the axes are. Biplanar takes two samples per map instead of three, for nearly the same look. `Tiling` doesn't apply, as there are no UVs.

## S_LitCallisto and S_LitMaskCallisto

`S_LitCallisto` (`M_LitCallisto`) and `S_LitMaskCallisto` (`M_LitMaskCallisto`) are `S_Lit` and `S_LitMask` with the Callisto BRDF, from [The Rendering of The Callisto Protocol](https://advances.realtimerendering.com/s2023/SIGGRAPH2023-Advances-The-Rendering-of-The-Callisto-Protocol-JimenezPetersen.pdf) (Jimenez and Petersen, SIGGRAPH 2023 Advances, slides 70 to 111). It is a Lambert diffuse and GGX specular, which is what it is at its defaults, with controls on top that each change one thing, for matching a material to a reference. Besides their base shader's properties and maps, both have these:

| Property | Default | |
|:---------|:--------|:--|
| `DiffuseFresnel`, `DiffuseFresnelColor` | 1, white | brightens (above 1) or darkens (below 1) the diffuse at grazing angles, tinted by the color. For eyes and teeth, which look too dark from the side once they are right from the front. |
| `DiffuseFresnelFalloff`, `DiffuseFresnelTangentFalloff` | 0.75, 0.75 | how quickly towards grazing it builds up, and how much of it stays where the surface leans away from the light and the camera |
| `Retroreflection`, `RetroreflectionColor` | 1, white | brightens or darkens the light that comes back towards a light beside the camera, which flattens or rounds the shape. For skin, where it gives the green at the silhouette. |
| `RetroreflectionFalloff`, `RetroreflectionTangentFalloff` | 0.75, 0.75 | as for the diffuse Fresnel |
| `SmoothTerminator` | 0 | above 0 the light fades out before it reaches the terminator, the edge between lit and unlit, and below 0 it holds on longer. It leaves the retroreflection and grazing areas alone. |
| `SmoothTerminatorLength` | 0.5 | how far from the terminator that reaches |
| `SpecularFresnelFalloff` | 0.5 | Schlick's Fresnel at 0.5. Lower narrows the bright reflections at grazing angles and 0 removes them, higher widens them and 1 reflects everything as at a grazing angle. For backlit skin. |
| `DualSpecularOpacity`, `DualSpecularRoughnessScale` | 0, 2 | how much of a second highlight is used instead of the first, and its roughness as a multiple of the material's, for highlights one can't match. At 0 the second one costs nothing. |

The falloffs work alike: 0.5 is Schlick's exponent of 5, lower is a higher exponent and so a narrower effect, and 1 is an exponent of 0, which applies the effect everywhere.

- **Not as published:** the talk doesn't give the dual specular's math, only its two controls, so it blends two GGX highlights as Unreal's dual specular does. The talk's `Specular`, a dielectric's reflectance, is left out, and stays 4% as in the other lit shaders.
- **Ambient light** is shaded as in `S_Lit`, so a scene lit only by it shows none of the controls.
- **Presets:** `crimson/callisto_presets.hlsli` has the talk's values for ten measured materials as `CallistoParams`. Each one looks like its material only with the base color, roughness and metallic the talk fitted alongside it, which its comment gives.
- **A shader of your own** picks the Callisto BRDF by calling `ComputeLightingCallisto` with a `CallistoParams` instead of `ComputeLightingBurley`. Start one from `DefaultCallistoParams()` or a preset, or fill it in from the material's properties as `GetMaterialCallistoParams()` does in these two shaders.

## S_Unlit

Draws `Color` times `ColorMap` with no lighting. Its alpha blends when the material is Transparent, and cuts out at `AlphaCutoff` when it is Cutout. `Tiling` multiplies the UVs.

## Debug views

- **`S_DebugNormals`** (`M_DebugNormals`) shows the world space normal as a color, `normal * 0.5 + 0.5`: +X is red, +Y is green and +Z is blue. Back faces get the normal flipped towards the camera, as a double-sided surface would be shaded.
- **`S_DebugUV`** (`M_DebugUV`) draws a checkerboard in UV space, 20 squares per UV unit times `Tiling`. Stretched squares mean distorted UVs, squares of different sizes on neighbouring surfaces mean the texture is spread thinner or packed denser there, and a pattern that jumps along a line marks a seam.

The debug colors are tone mapped like the rest of the scene, so they are close to, not exactly, the values they stand for.
