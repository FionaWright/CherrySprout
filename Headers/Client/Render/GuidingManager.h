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

class GuidingManager
{
public:
    void Init(D3D* d3d);
    void ResetTrees(D3D* d3d, const Scene* scene, const std::vector<ObjectTransform>& transforms);

private:
    D12Resource m_sdTree;
    D12Resource m_quadTreeHeapPing;
    D12Resource m_quadTreeHeapPong;

    uint32_t m_iterationIndex = 0;

    D12Resource m_quadTreeUpdates;
    D12Resource m_sdTreeUpdatesRW;
    D12Resource m_sdTreeUpdatesReadback;

    D12Resource m_linearAllocator;
    D12Resource m_shaderReturnNewRootIdxRW;
    D12Resource m_shaderReturnNewRootIdxReadback;

    Pipeline m_pipelineCopyQuad;
    RootSig m_rootSigCopyQuad;
    DescriptorSet m_setCopyQuad;
    RootConstants m_rootConstantsCopyQuad;

    std::vector<SdTreeNode> m_cpuSdTree;
    std::vector<SdTreeUpdate> m_cpuSdTreeUpdates;

    uint32_t m_sdTreeNodeCount = 0;

    UploadHeap m_sdUploadHeap;
};

#endif