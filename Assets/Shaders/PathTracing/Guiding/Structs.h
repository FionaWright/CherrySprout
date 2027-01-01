#ifndef H_GUIDING_STRUCTS_H
#define H_GUIDING_STRUCTS_H

#include "ErrorCodes/Processing.h"
#include "Utils/HlslGlue.h"
#include "Utils/Constants.h"

// TODO: Have pass after rebuild where flux of parents is ensured to be sum of children?

#define SD_TREE_MAX_DEPTH 1000
#define SD_TREE_MAX_NODES 500000
#define QUAD_TREE_HEAP_SIZE 50000000
#define QUAD_TREE_MAX_SEARCH_DEPTH 10000
#define DIR_DIST_MAX_UPDATES (1920 * 1080 * MAX_RAY_DEPTH)
#define MAX_DIR_DIST_COUNT (500000)
#define COPY_QUAD_TREE_MAX_ITERATIONS 10000
#define REBUILD_QUAD_TREE_MAX_ITERATIONS 10000
#define WRITE_QUAD_FILTERED_MAX_ITERATIONS 10000
#define MAX_UPDATES_PER_TREE_SEARCHED 1000000
#define MAX_VMM_MERGE_ITERATIONS 10000

#define QUAD_TREE_CHILD_FLUX_CHECK_ENABLED 0
#define QUAD_TREE_CHILD_FLUX_CHECK_THRESHOLD 0.01f

#define VMM_STARTING_NUM_COMPONENTS 4
#define VMM_MAX_COMPONENTS 16 // TODO: 4
#define VMM_SPLIT_THRESHOLD 0.5
#define VMM_MERGE_THRESHOLD 0.025

#define SUBDIVISION_ENABLED 0
#define PRUNING_ENABLED 0

#define UNLIMITED_S_DIV_PER_ITER_ENABLED 1

#define DBG_GUIDING_PRINTING_ENABLED 1

//#define GUIDING_SPATIAL_SPLIT_C 12000
#define GUIDING_SPATIAL_SPLIT_C 4000

struct SdTreeNode
{
    hlsl::uint QuadTreeIdx; // UINT_MAX -> Non-leaf node
    hlsl::float3 MinBounds;
    hlsl::float3 MaxBounds;

    hlsl::uint ChildIdx[2];
};

#define QUAD_TREE_CHILD_NW 0
#define QUAD_TREE_CHILD_SW 1
#define QUAD_TREE_CHILD_SE 2
#define QUAD_TREE_CHILD_NE 3

struct QuadTree
{
    hlsl::uint RootNodeIdx;
};

// TODO: Pack?
// TODO: Use higher precision method for Width? Fixed point?
struct QuadTreeNode
{
    hlsl::uint IsLeafNode; // TODO: Flags
    hlsl::uint QuadTreeIdx;

    hlsl::float2 MinBounds;
    float Width; // TODO: Width and MinBounds could be redundant?
    float Flux;

    hlsl::uint ChildIdx[4];
};

struct VMF
{
    // Parameters:
    hlsl::float3 Mu;
    float Kappa; // TODO: Can be compressed into mu
    float Weight;

    // Propagation Variables:
    hlsl::float3 SampleMeanDirection;
    float SampleLength;
    float C_split;
};

struct VMM
{
    VMF Vmfs[VMM_MAX_COMPONENTS];
    hlsl::uint NumComponents;

    float TotalFlux;
    hlsl::uint TotalSampleCount;
};

struct VmmUpdateScratch
{
    // TODO: Rename
    float v[VMM_MAX_COMPONENTS];
    float V;
};

struct DirDistUpdate
{
    hlsl::uint QuadTreeIdx;
    float Irradiance; // Flux / m^2

    hlsl::float2 UV_or_MinFootprint;
    float FootprintWidth;
};

struct SdTreeUpdate // One per leaf node
{
    hlsl::uint NumVerticesOverIteration;
    hlsl::uint NumDirDistUpdates; // TODO: uint16_t?
};

struct BucketInfo
{
    hlsl::uint Offset;
    hlsl::uint Cursor;
};

struct LinearAllocator
{
    hlsl::uint CurrentHeapIdx;
    hlsl::uint CurrentDirDistIdx;
    hlsl::uint CurrentUpdateIdx;
    hlsl::uint ErrorCode;
};

struct HeapIdxPair
{
    hlsl::uint OldIdx;
    hlsl::uint NewIdx;
};

inline HeapIdxPair CreateHeapIdxPair(const hlsl::uint oldIdx, const hlsl::uint newIdx)
{
    HeapIdxPair pair;
    pair.OldIdx = oldIdx;
    pair.NewIdx = newIdx;
    return pair;
}

#endif