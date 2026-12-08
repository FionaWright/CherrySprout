#ifndef H_GUIDING_STRUCTS_H
#define H_GUIDING_STRUCTS_H

#include "Utils/HlslGlue.h"

#define SD_TREE_MAX_DEPTH 10
#define SD_TREE_MAX_NODES 4096
#define QUAD_TREE_MAX_DEPTH 20
#define MAX_QUAD_TREE_COUNT 100
#define QUAD_TREE_MAX_NODES 300
#define QUAD_TREE_MAX_UPDATES (1920 * 1080)

// TODO: Assert indices less than max

struct SdTreeNode
{
    hlsl::uint QuadTreeIdx; // UINT_MAX -> Non-leaf node
    hlsl::float3 MinBounds;
    float Width;

    hlsl::uint ChildIdx[2];
};

#define QUAD_TREE_CHILD_NW 0
#define QUAD_TREE_CHILD_SW 1
#define QUAD_TREE_CHILD_SE 2
#define QUAD_TREE_CHILD_NE 3

struct QuadTreeNode
{
    hlsl::uint ChildIdx[4];
    float ChildFlux[4];

    hlsl::uint IsLeafNode;
    hlsl::float2 MinBounds;
    float Width;

    float Flux;
    hlsl::uint SampleCount; // TODO: Needed?
};

struct QuadTreeUpdate
{
    hlsl::uint QuadTreeIdx_Or_UpdateIdx;
    hlsl::float2 UV;
    float FluxSample;
};

struct SdTreeUpdate // One per leaf node
{
    hlsl::uint NumVertices;
};

#endif