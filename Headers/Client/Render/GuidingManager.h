#ifndef H_GUIDING_MANAGER_H
#define H_GUIDING_MANAGER_H

#include <vector>

#include "HWI/D12Resource.h"
#include "HWI/D3D.h"
#include "HWI/DescriptorSet.h"
#include "HWI/Pipeline.h"
#include "HWI/RootConstants.h"
#include "HWI/RootSig.h"
#include "HWI/UploadHeap.h"

#include "PathTracing/Guiding/Structs.h"
#include "Scene/Scene.h"

enum class PathGuidingState : uint32_t
{
    eIdle,
    eRunPathTrace,
    eScheduleRunPathTraceMultiple,
    eRunPathTraceMultiple,
    eUpdateTrees,
    eFreeRoam,
    eReset,
    eCount
};

// TODO: Make quad tree heap not allocated unless required

class GuidingManager
{
public:
    void Init(const D3D* d3d, Heap* heap);
    void UpdatePipelines(ID3D12Device* device, const std::vector<std::string>& compileArgs, bool isVmmEnabled);
    void ResetTrees(D3D* d3d, const Scene* scene);
    void UpdateAndRebuildTrees(D3D* d3d, const Heap* heap, bool isVmmEnabled, bool updateSpatial, bool updateDirectional, bool crashOnException);
    void PropagateQuadTreeFlux(D3D* d3d, const Heap* heap, bool isVmmEnabled, bool updateDirectional, bool crashOnException);

    void CheckForException(D3D* d3d, bool verbose, bool crash);

    [[nodiscard]] D12Resource* GetSdTree() { return &m_sdTree; }
    [[nodiscard]] D12Resource* GetSdUpdateList() { return &m_sdTreeUpdatesRW; }
    [[nodiscard]] D12Resource* GetDirDistUpdateList() { return &m_dirDistUpdates; }
    [[nodiscard]] D12Resource* GetLinearAllocator() { return &m_linearAllocatorRW; }
    [[nodiscard]] D12Resource* GetQuadTrees() { return &m_quadTrees; }
    [[nodiscard]] D12Resource* GetVMMs() { return &m_vmms; }
    [[nodiscard]] D12Resource* GetCurrentQuadTreeHeap() { return (m_iterationIndex & 1) == 0 ? &m_quadTreeHeapPing : &m_quadTreeHeapPong; }

    [[nodiscard]] uint32_t GetSdTreeNumNodes() const { return m_sdTreeNodeCount; }
    [[nodiscard]] uint32_t GetDirDistCount() const { return m_dirDistCount; }
    [[nodiscard]] uint32_t GetQuadHeapCount() const { return m_quadHeapNodeCount; }
    [[nodiscard]] uint32_t GetSpatialTreeMaxDepth() const { return m_spatialTreeMaxDepth; }
    [[nodiscard]] uint32_t GetQuadTreeUpdateCount() const { return m_numDirDistUpdates; }

    [[nodiscard]] uint32_t GetIterationIndex() const { return m_iterationIndex; }

private:
    void subdivideSpatialNode(D3D* d3d, const Heap* heap, uint32_t nodeIdx, uint32_t channel, bool isVmmEnabled, bool crashOnException);
    void updateSpatialNode(D3D* d3d, const Heap* heap, uint32_t depth, uint32_t nodeIdx, bool isVmmEnabled, float splitVertexCountThreshold, bool
                           crashOnException);
    void resetCounters(D3D* d3d, bool isEndOfIteration);

    uint32_t m_iterationIndex = 0;
    uint32_t m_dirDistCount = 1;
    uint32_t m_sdTreeNodeCount = 1;
    uint32_t m_quadHeapNodeCount = 1;
    uint32_t m_spatialTreeMaxDepth = 1;
    uint32_t m_numDirDistUpdates = 0;

    D12Resource m_sdTree;
    D12Resource m_quadTrees;
    D12Resource m_vmms;
    D12Resource m_vmmUpdateScratch;
    D12Resource m_quadTreeHeapPing;
    D12Resource m_quadTreeHeapPong;
    D12Resource m_dirDistUpdates;
    D12Resource m_dirDistUpdatesSorted;
    D12Resource m_sdTreeUpdatesRW;
    D12Resource m_sdTreeUpdatesReadback;
    D12Resource m_bucketInfo;

    D12Resource m_linearAllocatorRW;
    D12Resource m_linearAllocatorReadback;

    Pipeline m_pipelineCopyQuad;
    RootSig m_rootSigCopyQuad;
    DescriptorSet m_setCopyQuad;
    RootConstants m_rootConstantsCopyQuad;

    Pipeline m_pipelineCopyVMM;
    RootSig m_rootSigCopyVMM;
    DescriptorSet m_setCopyVMM;
    RootConstants m_rootConstantsCopyVMM;

    Pipeline m_pipelineBucketOffsets;
    Pipeline m_pipelineBucketScatter;
    RootSig m_rootSigBucketSort;
    DescriptorSet m_setBucketSort;

    Pipeline m_pipelineRebuildQuad;
    Pipeline m_pipelinePropagateQuad;
    RootSig m_rootSigPropagateQuad;
    DescriptorSet m_setPropagateQuad;
    RootConstants m_rootConstantsPropagateQuad;

    Pipeline m_pipelineRebuildVMM;
    Pipeline m_pipelinePropagateVMM;
    RootSig m_rootSigPropagateVMM;
    DescriptorSet m_setPropagateVMM;

    std::vector<SdTreeNode> m_cpuSdTree;
    std::vector<SdTreeUpdate> m_cpuSdTreeUpdates;

    UploadHeap m_sdUploadHeap;
};

#endif