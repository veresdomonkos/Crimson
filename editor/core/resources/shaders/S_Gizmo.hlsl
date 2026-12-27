// What the Scene view's gizmos are drawn with, over the scene's picture. The vertices are in clip space already, with how
// deep what they stand for is, and where that is behind the scene's depth they are faded.
#include "crimson/bindings.hlsli"

Texture2D SceneDepth : register(t0, space1);

struct VertexInput
{
    float3 Position : POSITION; // in clip space, and the depth
    float3 Anchor : TEXCOORD0;  // where the scene's depth is looked up, and what is left of the alpha behind it
    float4 Color : COLOR;
};

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float Depth : TEXCOORD0;
    float3 Anchor : TEXCOORD1;
    float4 Color : COLOR;
};

VertexOutput VSMain(VertexInput input)
{
    VertexOutput output;
    output.ClipPosition = float4(input.Position.xy, 0.0, 1.0);
    output.Depth = input.Position.z;
    output.Anchor = input.Anchor;
    output.Color = input.Color;
    return output;
}

float4 PSMain(VertexOutput input) : SV_Target
{
    float4 color = input.Color;

    if (input.Depth > SceneDepth.Sample(PointClamp, input.Anchor.xy).r)
        color.a *= input.Anchor.z;

    return color;
}
