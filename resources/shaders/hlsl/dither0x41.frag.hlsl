Texture2D uGrain : register(t0, space2);
SamplerState uGrainSampler : register(s0, space2);
Texture2D uScene : register(t1, space2);
SamplerState uSceneSampler : register(s1, space2);

cbuffer Dither041 : register(b0, space3)
{
    float4 uGrainUV[3];
    float4 uGrainAlpha;
};

struct PSInput
{
    float4 position : SV_Position;
    float2 vUV : TEXCOORD0;
    float2 vDstUV : TEXCOORD1;
    float4 uColor : TEXCOORD2;
    float4 fogW : TEXCOORD3;
};

float4 main(PSInput input) : SV_Target0
{
    uint width, height;
    uScene.GetDimensions(width, height);
    // Sample the captured destination at the pixel being written.
    float2 sceneUV = input.position.xy / float2(width, height);
    float3 scene = uScene.SampleLevel(uSceneSampler, sceneUV, 0.0).rgb;
    int3 cd = (int3)round(saturate(scene) * 255.0);

    [unroll]
    for (int pass = 0; pass < 3; ++pass)
    {
        float4 rect = uGrainUV[pass];
        float2 uv = lerp(rect.xy, rect.zw, input.vUV);
        float4 grain = uGrain.Sample(uGrainSampler, uv);

        // MODULATE, then ALPHA=0x41 (A=Cd, B=Cs, C=As, D=Cd).
        // The GS clamps the framebuffer after each pass.
        int3 cs = (int3)round(grain.rgb * input.uColor.rgb * 255.0);
        int ta = (int)round(grain.a * uGrainAlpha.w);
        int va = (int)uGrainAlpha[pass];
        int a = min((ta * va) >> 7, 255);
        cd = clamp(cd + (((cd - cs) * a) >> 7), 0, 255);
    }

    return float4((float3)cd / 255.0, 1.0);
}
