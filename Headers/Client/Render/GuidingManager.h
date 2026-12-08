#ifndef H_GUIDING_MANAGER_H
#define H_GUIDING_MANAGER_H

#include <cmath>
#include <complex.h>
#include <vector>

#include "HWI/D12Resource.h"
#include "HWI/D3D.h"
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
    D12Resource m_quadTrees[MAX_QUAD_TREE_COUNT];

    uint32_t m_iterationIndex = 0;

    D12Resource m_quadTreeUpdates;
    D12Resource m_sdTreeUpdatesRW;
    D12Resource m_sdTreeUpdatesReadback;

    std::vector<SdTreeNode> m_cpuSdTree;
};

#endif