#include "Utils/CBVs.h"
#include "Utils/SharedUtils.h"

ConstantBuffer<CbvFilterBloom> gCBV : register(b0);

Texture2D<float4> gSource : register(t0);
RWTexture2D<float4> gDest : register(u0);

SamplerState gSamplerLinear : register(s0);

float3 Downsample(float2 uv, float2 texelSize, Texture2D source)
{
    float x = texelSize.x;
    float y = texelSize.y;

    float3 a = source.SampleLevel(gSamplerLinear, uv + float2(-2*x,  2*y), 0).rgb;
    float3 b = source.SampleLevel(gSamplerLinear, uv + float2( 0,    2*y), 0).rgb;
    float3 c = source.SampleLevel(gSamplerLinear, uv + float2( 2*x,  2*y), 0).rgb;

    float3 d = source.SampleLevel(gSamplerLinear, uv + float2(-2*x,  0), 0).rgb;
    float3 e = source.SampleLevel(gSamplerLinear, uv, 0).rgb;
    float3 f = source.SampleLevel(gSamplerLinear, uv + float2( 2*x,  0), 0).rgb;

    float3 g = source.SampleLevel(gSamplerLinear, uv + float2(-2*x, -2*y), 0).rgb;
    float3 h = source.SampleLevel(gSamplerLinear, uv + float2( 0,   -2*y), 0).rgb;
    float3 i = source.SampleLevel(gSamplerLinear, uv + float2( 2*x, -2*y), 0).rgb;

    float3 j = source.SampleLevel(gSamplerLinear, uv + float2(-x,  y), 0).rgb;
    float3 k = source.SampleLevel(gSamplerLinear, uv + float2( x,  y), 0).rgb;
    float3 l = source.SampleLevel(gSamplerLinear, uv + float2(-x, -y), 0).rgb;
    float3 m = source.SampleLevel(gSamplerLinear, uv + float2( x, -y), 0).rgb;

    float3 downsample = e * 0.125;

    downsample += (a + c + g + i) * 0.03125;
    downsample += (b + d + f + h) * 0.0625;
    downsample += (j + k + l + m) * 0.125;

    return downsample;
}

float3 Upsample(float2 uv, float filterRadius, Texture2D source)
{
    float x = filterRadius;
    float y = filterRadius;

    float3 a = source.SampleLevel(gSamplerLinear, uv + float2(-x,  y), 0).rgb;
    float3 b = source.SampleLevel(gSamplerLinear, uv + float2( 0,  y), 0).rgb;
    float3 c = source.SampleLevel(gSamplerLinear, uv + float2( x,  y), 0).rgb;

    float3 d = source.SampleLevel(gSamplerLinear, uv + float2(-x,  0), 0).rgb;
    float3 e = source.SampleLevel(gSamplerLinear, uv, 0).rgb;
    float3 f = source.SampleLevel(gSamplerLinear, uv + float2( x,  0), 0).rgb;

    float3 g = source.SampleLevel(gSamplerLinear, uv + float2(-x, -y), 0).rgb;
    float3 h = source.SampleLevel(gSamplerLinear, uv + float2( 0, -y), 0).rgb;
    float3 i = source.SampleLevel(gSamplerLinear, uv + float2( x, -y), 0).rgb;

    float3 upsample = e * 4.0;

    upsample += (b + d + f + h) * 2.0;
    upsample += (a + c + g + i);

    return upsample * (1.0 / 16.0);
}