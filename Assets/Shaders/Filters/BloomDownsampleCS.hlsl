#define HORIZONTAL

#include "Utils/CBVs.h"
#include "Filters/Bloom.hlsli"

[numthreads(16, 16, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint2 pixelCoord = DTid.xy;

    uint2 dim;
    gDest.GetDimensions(dim.x, dim.y);

	uint2 dimSrc;
    gSource.GetDimensions(dimSrc.x, dimSrc.y);

    if (any(pixelCoord >= dim))
        return;

	float2 texelSize = 1.0f / (float2) dim;
	float2 uv = (float2(pixelCoord) + 0.5) * texelSize;

	float2 texelSizeSrc = 1.0f / (float2) dimSrc;

    gDest[pixelCoord].rgb = Downsample(uv, texelSizeSrc, gSource);
}