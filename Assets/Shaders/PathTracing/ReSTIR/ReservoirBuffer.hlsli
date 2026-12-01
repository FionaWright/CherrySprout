#ifndef H_RESERVOIR_BUFFER_H
#define H_RESERVOIR_BUFFER_H

#include "PathTracing/FeatFlags/FeatFlags.hlsli"

/*

Reservoir Buffer:
W = Frame Width
H = Frame Height

N = WxH

- ReservoirxN - Reservoirs Ping
- ReservoirxN - Reservoirs Pong
- ReservoirxN - Previous Frame Reservoirs

Initial Candidates -> (Ping)
Temporal (Ping -> Pong, Prev)
Spatial (Pong -> Ping)

*/

#if FEAT_ADV_D(RestirDI) || FEAT_ADV_D(RestirGI) || FEAT_ADV_D(RestirPT) || FEAT_ADV_D(RestirPG)

uint GetReservoirBufferBase_Ping(uint2 dim)
{
    return 0;
}
uint GetReservoirBufferBase_Pong(uint2 dim)
{
    return dim.x * dim.y;
}
uint GetReservoirBufferBase_Prev(uint2 dim)
{
    return 2 * dim.x * dim.y;
}
uint GetReservoirBufferIndexLocal(uint2 dim, uint2 pixelCoord)
{
    return pixelCoord.y * dim.x + pixelCoord.x;
}

uint GetReservoirBufferIndex_Ping(uint2 dim, uint2 pixelCoord)
{
    return GetReservoirBufferBase_Ping(dim) + GetReservoirBufferIndexLocal(dim, pixelCoord);
}
uint GetReservoirBufferIndex_Pong(uint2 dim, uint2 pixelCoord)
{
    return GetReservoirBufferBase_Pong(dim) + GetReservoirBufferIndexLocal(dim, pixelCoord);
}
uint GetReservoirBufferIndex_Previous(uint2 dim, uint2 pixelCoord)
{
    return GetReservoirBufferBase_Prev(dim) + GetReservoirBufferIndexLocal(dim, pixelCoord);
}

uint GetReservoirBufferIndex_InitialCandidatesOutput(uint2 dim, uint2 pixelCoord)
{
    return GetReservoirBufferIndex_Ping(dim, pixelCoord);
}

uint GetReservoirBufferIndex_TemporalInput(uint2 dim, uint2 pixelCoord)
{
    return GetReservoirBufferIndex_Ping(dim, pixelCoord);
}
uint GetReservoirBufferIndex_TemporalOutput(uint2 dim, uint2 pixelCoord)
{
    return GetReservoirBufferIndex_Pong(dim, pixelCoord);
}

uint GetReservoirBufferIndex_SpatialInput(uint2 dim, uint2 pixelCoord, bool temporalEnabled)
{
    if (temporalEnabled)
        return GetReservoirBufferIndex_Pong(dim, pixelCoord);
    else
        return GetReservoirBufferIndex_Ping(dim, pixelCoord);
}
uint GetReservoirBufferIndex_SpatialOutput(uint2 dim, uint2 pixelCoord, bool temporalEnabled)
{
    if (temporalEnabled)
        return GetReservoirBufferIndex_Ping(dim, pixelCoord);
    else
        return GetReservoirBufferIndex_Pong(dim, pixelCoord);
}

uint GetReservoirBufferIndex_Final(uint2 dim, uint2 pixelCoord, bool temporalEnabled, bool spatialEnabled)
{
    if (temporalEnabled)
    {
        if (spatialEnabled)
            return GetReservoirBufferIndex_Ping(dim, pixelCoord);
        else
            return GetReservoirBufferIndex_Pong(dim, pixelCoord);
    }

    if (spatialEnabled)
        return GetReservoirBufferIndex_Pong(dim, pixelCoord);
    else
        return GetReservoirBufferIndex_Ping(dim, pixelCoord);
}

uint GetContextBufferBase_Ping(uint2 dim)
{
    return 0;
}
uint GetContextBufferBase_Pong(uint2 dim)
{
    return dim.x * dim.y;
}

uint GetContextBufferIndex_Local(uint2 dim, uint2 pixelCoord)
{
    return pixelCoord.y * dim.x + pixelCoord.x;
}

uint GetContextBufferIndex_Ping(uint2 dim, uint2 pixelCoord)
{
    return GetContextBufferIndex_Local(dim, pixelCoord) + GetContextBufferBase_Ping(dim);
}
uint GetContextBufferIndex_Pong(uint2 dim, uint2 pixelCoord)
{
    return GetContextBufferIndex_Local(dim, pixelCoord) + GetContextBufferBase_Pong(dim);
}

uint GetContextBufferIndex(uint2 dim, uint2 pixelCoord)
{
    return (gSettings.FrameIdx & 1) == 0 ? GetContextBufferIndex_Ping(dim, pixelCoord) : GetContextBufferIndex_Pong(dim, pixelCoord);
}
uint GetContextBufferIndex_Prev(uint2 dim, uint2 pixelCoord)
{
    return (gSettings.FrameIdx & 1) == 0 ? GetContextBufferIndex_Pong(dim, pixelCoord) : GetContextBufferIndex_Ping(dim, pixelCoord);
}

#else

uint GetReservoirBufferBase_Ping(uint2 dim) { return 0; }
uint GetReservoirBufferBase_Pong(uint2 dim) { return 0; }
uint GetReservoirBufferBase_Prev(uint2 dim) { return 0; }
uint GetReservoirBufferIndexLocal(uint2 dim, uint2 pixelCoord) { return 0; }

uint GetReservoirBufferIndex_Ping(uint2 dim, uint2 pixelCoord) { return 0; }
uint GetReservoirBufferIndex_Pong(uint2 dim, uint2 pixelCoord) { return 0; }
uint GetReservoirBufferIndex_Previous(uint2 dim, uint2 pixelCoord) { return 0; }

uint GetReservoirBufferIndex_InitialCandidatesOutput(uint2 dim, uint2 pixelCoord) { return 0; }

uint GetReservoirBufferIndex_TemporalInput(uint2 dim, uint2 pixelCoord) { return 0; }
uint GetReservoirBufferIndex_TemporalOutput(uint2 dim, uint2 pixelCoord) { return 0; }

uint GetReservoirBufferIndex_SpatialInput(uint2 dim, uint2 pixelCoord, bool temporalEnabled) { return 0; }
uint GetReservoirBufferIndex_SpatialOutput(uint2 dim, uint2 pixelCoord, bool temporalEnabled) { return 0; }

uint GetReservoirBufferIndex_Final(uint2 dim, uint2 pixelCoord, bool temporalEnabled, bool spatialEnabled) { return 0; }

uint GetContextBufferBase_Ping(uint2 dim) { return 0; }
uint GetContextBufferBase_Pong(uint2 dim) { return 0; }

uint GetContextBufferIndex_Local(uint2 dim, uint2 pixelCoord) { return 0; }

uint GetContextBufferIndex_Ping(uint2 dim, uint2 pixelCoord) { return 0; }
uint GetContextBufferIndex_Pong(uint2 dim, uint2 pixelCoord) { return 0; }

uint GetContextBufferIndex(uint2 dim, uint2 pixelCoord) { return 0; }
uint GetContextBufferIndex_Prev(uint2 dim, uint2 pixelCoord) { return 0; }

#endif

#endif