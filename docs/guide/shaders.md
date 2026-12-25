# Writing shaders

For someone who writes a shader for a project: what it can use, what it has to declare, and how it gets to the screen. To pick a finished one, see [Built-in shaders](built-in-shaders.md).

Shaders are HLSL, with a `VSMain` and a `PSMain` in one `.hlsl` file. The same file runs on both backends:

```
.hlsl -> glslang -> SPIR-V -> Vulkan
                           -> SPIRV-Cross -> GLSL 4.5 -> OpenGL
```

glslang is linked into the engine, so shaders compile in the editor as they are saved. A texture can be passed to a function, as in `Fetch(Texture2D map, float2 uv)`, as SPIRV-Tools legalizes what glslang makes of it. The HLSL support is around Shader Model 5, so Shader Model 6 features such as wave ops and mesh shaders aren't available.

## Making one

**New Shader** in the Assets panel's right-click menu makes a lit shader to start from, with a color, metallic and roughness, and a color map. Give a material that shader, and the material's Inspector shows the properties and textures the shader declares.

- **Hot reload:** a project's shader reloads within half a second of being saved, along with its materials. If the new version doesn't compile, the error shows in the corner of the window and in the Console, and the last version that compiled stays.
- **Opening it:** double-click it in the Assets panel. That opens it in the **Script Editor** set in **Edit > Preferences**: VS Code, Visual Studio, Rider, CLion or any program. VS Code opens the project as its workspace, so the [HLSL Tools](https://marketplace.visualstudio.com/items?itemName=TimGJones.hlsltools) extension finds the engine's headers through the project's `shadertoolsconfig.json`.

## What a shader declares

Resources are grouped by how often they change:

| Space | Scope | Resources |
|:------|:------|:----------|
| `space0` | per frame | `FrameBlock` (`AmbientColor`, `Time` and `DeltaTime` in seconds), `Lights`, `Shadows`, `Objects`, `Views`, `ShadowAtlas` and the samplers `LinearWrap`, `LinearClamp`, `PointClamp`, `ShadowCompare` |
| `space1` | per material, **optional** | one constant buffer (`b0`) and any textures (`t0` and up), both looked up by name |
| push constant | per draw | `DrawData` (`ObjectIndex`, `ViewIndex`) |

A draw's object and camera are entries of the frame's `Objects` and `Views`, picked by the draw's indices. `GetObjectData()` returns the object's `Transform` and `NormalMatrix`, and `GetView()` the camera's `ViewProj` and `CameraPosition`, in either stage. The camera is the scene's in the main pass and a light's in the shadow pass, so a shader never reads `Views` by an index of its own. `WorldToClip` and the other helpers in `crimson/transforms.hlsli` already go through them.

`crimson/bindings.hlsli` declares the standard ones, so shaders include it instead of restating them, and a material shader declares only its own:

```hlsl
#include "crimson/lighting.hlsli"

cbuffer MaterialBlock : register(b0, space1)
{
    float4 Color; // @default 1 1 1 1
    float Roughness; // @default 0.5 @range 0 1
};

Texture2D Albedo : register(t0, space1);
Texture2D Bumps : register(t1, space1); // @default normal

// VSMain uses GetObjectData() and GetView(), PSMain fills in a Surface for ComputeLightingBurley() and uses Albedo.Sample(LinearWrap, uv)
```

- **Discovery:** material properties and textures are found with SPIRV-Reflect, so the shader is the only place they're declared. The standard blocks are checked against the engine's structs.
- **Material properties** are the 32-bit `float`, `int`, `uint` and `bool` scalars, vectors and matrices of the material block. Arrays, structs and 16- or 64-bit members load with a warning, aren't properties and stay zero.
- **A matrix** can't be set by a material, only from C++. It is stored the way the shader declared it (`row_major` or not), and its numbers are listed row by row in an `@default`.
- **When a property's type changes,** as when a `float` becomes a `float3`, materials keep the numbers they have and warn once. Ints are rounded.
- **Unused textures:** a texture the shader declares but never samples still shows as a material texture. The declarations are read before the unused ones are removed.
- **Samplers:** materials share the samplers in `space0`, and can't declare their own.
- **Import errors:** a shader fails to import, with an error in the console, if it uses an unknown space or a standard resource whose type or size doesn't match the engine.
- **Vertex inputs:** meshes give `POSITION` (float3), `NORMAL` (float3), `TEXCOORD0` (float2) and `TANGENT` (float4: xyz along +U, w the side the bitangent is on, ±1, and 0 for a mesh without UVs). There are no vertex colors. Inputs take their locations from their order in the input struct, so declare them in this order; a shader can leave out the ones at the end.

### Annotations

The comment after a declaration says what materials start with:

| Annotation | On | Does |
|:-----------|:---|:-----|
| `@default 1 0.5 0` | a property | the value a material has until it sets its own. Without one, a property starts at zero. |
| `@range 0 1` | a number or a vector | a slider in the Inspector, between those values. On a vector, each component is kept between them. |
| `@default normal` | a texture | an empty slot samples a flat normal, which every backend provides. Without it, an empty slot samples white. |

A material property that's back at its `@default` isn't written to the `.mat` file, and **Reset to default** in the Inspector puts it there.

## The headers

Includes resolve relative to the shader's folder, then to the engine's shaders.

| Header | Has |
|:-------|:----|
| `crimson/bindings.hlsli` | the standard resources above, and `GetObjectData()` for the current draw |
| `crimson/math.hlsli` | `PI`, `TAU`, `HALF_PI`, `INV_PI`, `E`, `EPSILON`, `INV_SQRT3`, `FLT_MIN` and `FLT_MAX`, and `Pow5` and `SafePow`, a `pow` that gives 1 rather than NaN for 0 to the power of 0 |
| `crimson/transforms.hlsli` | `ObjectToWorldPosition`, `ObjectToWorldDirection`, `ObjectToWorldNormal`, `ObjectToWorldTangent`, `WorldToObjectPosition`, `WorldToObjectDirection`, `WorldToObjectNormal`, `WorldToClip`, `ObjectToClip`, `ObjectWorldPosition()`, `GetViewDirection`, and `TangentFrame` with `WorldToTangentDirection` and `TangentToWorldDirection` |
| `crimson/normals.hlsli` | unpacking normal maps (`UnpackNormalXYZ`, `UnpackNormalXY`, `ReconstructNormalZ`), `ApplyNormalStrength`, `ApplyNormalMap` and two ways to blend normals, `BlendNormalsDefault` and `BlendNormalsReoriented` |
| `crimson/projections.hlsli` | texturing without UVs: `SamplePlanar`, and biplanar and triplanar projection in the world or the object (`SampleTriplanarObject`, `SampleBiplanarWorld`, `SampleTriplanarNormalObject` and so on) |
| `crimson/parallax.hlsli` | `ParallaxOcclusion`, which finds the UV where the view ray meets a height map |
| `crimson/lighting.hlsli` | `Surface`, and the light leaving a point on a surface with the scene's lights, shadows and ambient light: `ComputeLightingBurley(Surface)` with Burley's diffuse, and `ComputeLightingCallisto(Surface, CallistoParams)` with the [Callisto BRDF](built-in-shaders.md#s_litcallisto-and-s_litmaskcallisto). `SampleLight` is how much of one light reaches the point, for a lighting function of your own. Includes `bindings`, `brdf`, `math` and `transforms`. |
| `crimson/shadows.hlsli` | `SampleShadow` and `SamplePointShadow`, how much of a light gets past what casts its shadow. `SampleLight` in `lighting` already uses them. |
| `crimson/brdf.hlsli` | the BRDFs' parts: `DistributionGGX`, `VisibilitySmithGGX`, `FresnelSchlick`, `EnvironmentBRDF` and `DiffuseBurley`, and for the Callisto BRDF `CallistoParams`, `DiffuseCallisto`, `CallistoTerminator` and `FresnelSchlickFalloff` |
| `crimson/callisto_presets.hlsli` | `CallistoParams` to start from: `DefaultCallistoParams()`, and the values the Callisto talk fitted to ten measured materials, such as `CallistoBlueFabric()` and `CallistoTwoLayerSilver()` |
| `crimson/color_space.hlsli` | converting colors: `REC709_TO_REC2020` and `REC2020_TO_REC709` for linear colors, `EncodeSrgb`, the PQ curve of HDR10 (`NitsToPq`, `PqToNits`), and `RgbToICtCp` and `ICtCpToRgb`, which take and give linear Rec.2020 in cd/m^2 |

## Depth passes

The shadows and the selection outline only need to know where a mesh is, so they draw it with its material's **depth version**: the shader's `VSMain`, and its `PSDepth` if it has one. A mesh's shadow therefore has whatever shape its shader gives it, with nothing extra to write for a shader that moves its vertices.

```hlsl
// Optional. Takes what VSMain outputs, returns nothing, and is only there to discard.
void PSDepth(VertexOutput input)
{
    clip(Mask.Sample(LinearWrap, input.UV).a - AlphaCutoff);
}
```

- **Without a `PSDepth`** there is no pixel shader in those passes at all, and the depth comes straight from `VSMain`.
- **It can use the material's properties and textures,** like `PSMain`, and what only it uses is still part of the material.
- **It must not sample `ShadowAtlas`,** as the shadow pass is drawing into it.
- **Every material draws there as opaque,** with its own cull mode, so a transparent mesh still casts its shadow.

## Cutout

A shader can have holes, for leaves and fences: declare a `float AlphaCutoff` property and end the pixel shader with `clip(alpha - AlphaCutoff)`.

- **Only a material whose render mode is Cutout** gets its `AlphaCutoff`. The others give the shader 0, so an opaque one never loses a pixel.
- **Put the `clip` last.** A discarded pixel stops at once, and what comes after it in the pixels around it, such as the derivatives that pick a texture's mip level, would be wrong.
- **Give it a `PSDepth`** that clips the same way, as `S_Lit` has, for the holes to show in the shadows and the selection outline too.

## Color and light

- **Colors in `.mat` files and lights are linear.** The scene renders in linear HDR and is tone mapped for the screen afterwards, so what a shader outputs is linear too. The Inspector's color swatches convert colors to show what they look like on screen.
- **A texture's `srgb` setting** decides whether it is converted to linear when it is sampled. [Textures and sRGB](assets.md#textures-and-srgb) says when to turn it off.
- **Light intensities are physical quantities**, as in glTF: illuminance for directional lights, and candela for point and spot lights. Light falls off with the square of the distance, and reaches zero at `Range`.
- **There is no image-based lighting yet** (#29), so `AmbientColor` counts as a uniform environment. Metals reflect that, so they look flat until there is an environment map.
