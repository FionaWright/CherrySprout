#include "System/pch.h"
#include "Apps/TcdProject/Headers/TcdProject.h"

#include <numeric>
#include <Render/ShadowMapManager.h>

#include "imgui.h"
#include "BxDFs/BxDFMode.h"
#include "Debug/GPUEventScoped.h"
#include "HWI/D3D.h"
#include "MicrofacetModels/MMTypes.h"
#include "PathTracing/Spaces.h"
#include "Raster/Utils/ShadowMapPuncInfo.h"
#include "Scene/Material.h"
#include "Scene/SceneCPU.h"
#include "System/FileHelper.h"
#include "System/Gui.h"
#include "System/GuiUtils.h"
#include "System/HighResolutionClock.h"
#include "System/TextureLoader.h"
#include "Utils/Constants.h"
#include "Utils/ConstantsCpp.h"
#include "Utils/Helper.h"
#include "Utils/Random.h"

struct SceneConfig
{
    std::string Name;
    std::string Filepath;

    XMFLOAT3 CameraPosition{0, 0, 0};
    XMFLOAT2 CameraPitchYaw{0, PI};
    float SceneScale = 1.0f;
};

#define RANDOM_ROTATION_ENABLED 1
#define RESTIR_TARGET_VISIBILITY_ENABLED 1

void TcdProject::instantiatePrefab(const Prefab* prefab, const XMFLOAT3 translation, const float rotation, std::vector<uint32_t>& instanceIndices, std::vector<uint32_t>& punctualIndices)
{
    const float rotationRadians = rotation * 2.0f * PI / 360.0f;
    const XMMATRIX translationMat = XMMatrixTranslation(translation.x, translation.y, translation.z);
    const XMMATRIX rotationMat = XMMatrixRotationRollPitchYaw(0.0f, rotationRadians, 0.0f);
    const XMMATRIX instanceMat = rotationMat * translationMat;

    for (unsigned int objectIndex : prefab->ObjectIndices)
    {
        ObjectInstance instance;
        instance.ObjectIndex = objectIndex;
        instance.M = m_sceneManager.GetScene().CPU.Objects[objectIndex].M * instanceMat;
        instance.MTI = XMMatrixTranspose(XMMatrixInverse(nullptr, instance.M));

        // Set Transform
        {
            XMVECTOR S;
            XMVECTOR R;
            XMVECTOR T;

            XMMatrixDecompose(
                &S,
                &R,
                &T,
                instance.M
            );

            XMStoreFloat3(&instance.Transform.Position, T);
            XMStoreFloat4(&instance.Transform.Rotation, R);
            XMStoreFloat3(&instance.Transform.Scale, S);
        }

        if (!m_objectInstanceTombstones.empty())
        {
            const uint32_t tombstone = m_objectInstanceTombstones.front();
            m_objectInstanceTombstones.pop();

            instanceIndices.emplace_back(tombstone);

            m_objectInstances[tombstone] = instance;
            m_objectInstanceIsTombstoned[tombstone] = false;
        }
        else
        {
            instanceIndices.emplace_back(static_cast<uint32_t>(m_objectInstances.size()));

            m_objectInstances.emplace_back(instance);
            m_objectInstanceIsTombstoned.emplace_back(false);
        }
    }

    for (auto light : prefab->Punctuals)
    {
        XMMATRIX lightT = XMMatrixTranslation(light.Position.x, light.Position.y, light.Position.z);
        lightT = lightT * instanceMat;

        // Set Transform
        {
            XMVECTOR S;
            XMVECTOR R;
            XMVECTOR T;

            XMMatrixDecompose(
                &S,
                &R,
                &T,
                lightT
            );
            XMStoreFloat3(&light.Position, T);
        }

        if (!m_punctualTombstones.empty())
        {
            const uint32_t tombstone = m_punctualTombstones.front();
            m_punctualTombstones.pop();

            punctualIndices.emplace_back(tombstone);

            m_punctualLights[tombstone] = light;
        }
        else
        {
            punctualIndices.emplace_back(static_cast<uint32_t>(m_punctualLights.size()));

            m_punctualLights.emplace_back(light);
        }
    }
}

void TcdProject::loadChunk(const uint32_t x, const uint32_t y)
{
    Chunk chunk;
    chunk.X = x;
    chunk.Y = y;
    chunk.IsTombstoned = false;

    const float xBase = (static_cast<float>(x) - MAX_WORLD_CHUNK_COUNT / 2.0f) * CHUNK_SIZE;
    const float yBase = (static_cast<float>(y) - MAX_WORLD_CHUNK_COUNT / 2.0f) * CHUNK_SIZE;

    auto funcLoadRoom = [&](const float offsetX, const float offsetY)
    {
        const bool flipX = static_cast<uint32_t>(offsetX) % 2 == 0;
        const bool flipY = static_cast<uint32_t>(offsetY) % 2 == 0;
        const bool useFlippedRoom = flipX ^ flipY;

        m_prefabSelectIdx = (m_prefabSelectIdx + ((std::rand() & 1) == 0 ? 1 : 2)) % m_prefabs.size();
        Prefab* randPrefab = &m_prefabs.at(m_prefabSelectIdx);
        bool validPrefabFound = !useFlippedRoom || randPrefab->IsFlippable;
        while (!validPrefabFound)
        {
            m_prefabSelectIdx = (m_prefabSelectIdx + ((std::rand() & 1) == 0 ? 1 : 2)) % m_prefabs.size();
            randPrefab = &m_prefabs.at(m_prefabSelectIdx);
            validPrefabFound = !useFlippedRoom || randPrefab->IsFlippable;
        }

#if RANDOM_ROTATION_ENABLED
        const float randRotation = static_cast<float>(std::rand() % 4) * 90.0f;
#else
        const float randRotation = 0.0f;
#endif

        const float xPos = xBase + ROOM_SIZE * offsetX;
        const float yPos = yBase + ROOM_SIZE * offsetY;

        if (useFlippedRoom)
            instantiatePrefab(&m_prefabRoomB, XMFLOAT3(xPos, 0.0f, yPos), 0.0f, chunk.ObjectInstanceIndices, chunk.PunctualLightIndices);
        else
            instantiatePrefab(&m_prefabRoomA, XMFLOAT3(xPos, 0.0f, yPos), 0.0f, chunk.ObjectInstanceIndices, chunk.PunctualLightIndices);

        instantiatePrefab(randPrefab, XMFLOAT3(xPos, 0.0f, yPos), randRotation, chunk.ObjectInstanceIndices, chunk.PunctualLightIndices);
    };

    funcLoadRoom(0,0);
    funcLoadRoom(0,1);
    funcLoadRoom(1,0);
    funcLoadRoom(1,1);

    CherryAssert(chunk.ObjectInstanceIndices[0] != chunk.ObjectInstanceIndices[1]);

    if (!m_chunkTombstones.empty())
    {
        const uint32_t tombstone = m_chunkTombstones.front();
        m_chunkTombstones.pop();

        m_worldChunks[x][y] = static_cast<uint16_t>(tombstone);
        m_chunks[tombstone] = chunk;
    }
    else
    {
        m_worldChunks[x][y] = static_cast<uint16_t>(m_chunks.size());
        m_chunks.emplace_back(chunk);
    }
}

void TcdProject::unloadChunk(const uint32_t chunkIdx)
{
    const Chunk& chunk = m_chunks[chunkIdx];
    CherryAssert(!chunk.IsTombstoned);

    for (uint32_t instanceIdx : chunk.ObjectInstanceIndices)
    {
        CherryAssert(!m_objectInstanceIsTombstoned[instanceIdx]);

        m_objectInstanceIsTombstoned[instanceIdx] = true;
        m_objectInstanceTombstones.push(instanceIdx);
    }

    for (uint32_t punctualIdx : chunk.PunctualLightIndices)
    {
        m_punctualLights[punctualIdx].Intensity = 0.0f;
        m_punctualTombstones.push(punctualIdx);
    }

    m_worldChunks[chunk.X][chunk.Y] = UINT16_MAX;

    m_chunks[chunkIdx].IsTombstoned = true;
    m_chunkTombstones.emplace(chunkIdx);
}

bool TcdProject::loadChunksInCameraRange(const Camera* camera)
{
    const XMFLOAT3 camPos = camera->GetPosition();
    const float camX = (camPos.x / CHUNK_SIZE) + MAX_WORLD_CHUNK_COUNT / 2.0f;
    const float camZ = (camPos.z / CHUNK_SIZE) + MAX_WORLD_CHUNK_COUNT / 2.0f;

    uint32_t loadedChunkCount = 0;

    for (int32_t xOffset = -UNLOADED_CHUNK_RANGE; xOffset <= UNLOADED_CHUNK_RANGE; ++xOffset)
        for (int32_t zOffset = -UNLOADED_CHUNK_RANGE; zOffset <= UNLOADED_CHUNK_RANGE; ++zOffset)
        {
            const int32_t x = static_cast<int32_t>(camX) + xOffset;
            const int32_t z = static_cast<int32_t>(camZ) + zOffset;

            if (x < 0 || z < 0 || x >= MAX_WORLD_CHUNK_COUNT || z >= MAX_WORLD_CHUNK_COUNT)
                continue;

            const uint32_t chunkIdx = m_worldChunks[x][z];

            const bool requireLoading = std::abs(xOffset) <= LOADED_CHUNK_RANGE && std::abs(zOffset) <= LOADED_CHUNK_RANGE;
            const bool isLoaded = chunkIdx != UINT16_MAX;
            if (requireLoading == isLoaded)
                continue;

            if (requireLoading)
            {
                loadChunk(x, z);
                loadedChunkCount++;
            }
            else
                unloadChunk(chunkIdx);
        }

    if (loadedChunkCount > 0)
        CherryPrint("Loaded " << loadedChunkCount << " chunks");
    return loadedChunkCount > 0;
}

void TcdProject::Init(D3D* d3d)
{
    App::Init(d3d);

    // Heaps, Matrices, etc
    {
        size_t maxCbvRequiredSize = 0;
        {
            maxCbvRequiredSize += Align(sizeof(CbvMatrices_VP), 256);
            maxCbvRequiredSize += Align(sizeof(CbvForward), 256);
            maxCbvRequiredSize += Align(sizeof(CbvShadowMapSample), 256);
            maxCbvRequiredSize += Align(sizeof(CbvPostProcessing), 256);
            maxCbvRequiredSize += Align(sizeof(CbvAO), 256);
            maxCbvRequiredSize += Align(sizeof(CbvFilterBloom), 256);
            maxCbvRequiredSize += Align(sizeof(CbvPathTracingSettings), 256);
            maxCbvRequiredSize += Align(sizeof(CbvRestirSettings), 256);
            maxCbvRequiredSize += Skybox::GetCbvRequiredSize();
            maxCbvRequiredSize += GBufferPrePass::GetCbvRequiredSize();
            maxCbvRequiredSize += ShadowMapManager::GetCbvRequiredSize();
        }

        constexpr size_t numDescriptors = 5000;
        constexpr size_t numSceneTextureDescriptors = 1000;
        m_heap.Init("Main Heap", d3d->GetDevice(), numDescriptors, numSceneTextureDescriptors, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        m_uploadHeapCBV.Init(d3d->GetDevice(), maxCbvRequiredSize);

        m_aspectRatio = static_cast<float>(Config::GetSystem().RtvWidth) / static_cast<float>(Config::GetSystem().RtvHeight);
        m_P = Config::ComputeProjectionMatrix();
        m_InvP = XMMatrixInverse(nullptr, m_P);

        m_cameraController.Init(XMFLOAT3(0,0,-5), 0, 0);
    }

    // Scene
    {
        SceneConfig sceneConfig = {
            .Name = "AllPrefabs",
            .Filepath = "Scenes/USD/TCD/AllPrefabs.usdc",
            .CameraPosition = {-0.276719, 0.445731, -0.879961},
            .CameraPitchYaw = {0.261301, 0.215631},
            .SceneScale = 1.0f
        };

        m_sceneManager.LoadScene(sceneConfig.Filepath.c_str(), sceneConfig.SceneScale);
        m_sceneManager.UploadScene(d3d, true);
        m_sceneManager.GenerateMipMaps(d3d, &m_heap);
        m_sceneManager.AddSceneTexturesToHeap(d3d, &m_heap);
    }

    // Initialize World
    {
        for (uint32_t x = 0; x < MAX_WORLD_CHUNK_COUNT; x++)
            for (uint32_t y = 0; y < MAX_WORLD_CHUNK_COUNT; y++)
                m_worldChunks[x][y] = UINT16_MAX;
    }

    // Init all prefabs
    {
        std::unordered_map<std::string, uint32_t> objectMap;

        for (uint32_t i = 0; i < m_sceneManager.GetScene().CPU.ObjectCount; i++)
        {
            std::string name = m_sceneManager.GetScene().CPU.Objects[i].Name;
            name = name.substr(0, name.find_first_of('_'));
            objectMap.insert({name, i});
        }

        auto funcLoadPrefab = [&](const std::string& name, const std::vector<std::string>& objects, const std::vector<PunctualLight>& punctuals, bool isFlippable = true)
        {
            Prefab prefab;

            for (const auto & objName : objects)
            {
                CherryAssert(objectMap.contains(objName));
                prefab.ObjectIndices.emplace_back(objectMap[objName]);
            }

            prefab.Punctuals = punctuals;

            prefab.IsFlippable = isFlippable;

            m_prefabMap.insert({name, m_prefabs.size()});
            return std::move(prefab);
        };

        PunctualLight lightPurple;
        lightPurple.Type = PunctualLightType::ePoint;
        lightPurple.Color = XMFLOAT3(1,0,1);
        lightPurple.Intensity = 100.0f;
        lightPurple.Position = XMFLOAT3(-2, 0.68f, 3);

        PunctualLight lightCyan;
        lightCyan.Type = PunctualLightType::ePoint;
        lightCyan.Color = XMFLOAT3(0,1,1);
        lightCyan.Intensity = 100.0f;
        lightCyan.Position = XMFLOAT3(-0.4, 1.22f, -1.5f);

        m_prefabRoomA = funcLoadPrefab("RoomA", {"Floor", "Wall1", "Wall2", "Wall3", "Wall4", "Door1", "Door2", "Door3", "Door4"}, {});
        m_prefabRoomB = funcLoadPrefab("RoomB", {"Floor", "Wall1B", "Wall2B", "Wall3B", "Wall4B"}, {});
        m_prefabs.emplace_back(funcLoadPrefab("Sphere Room", {"Sphere"}, {}));
        m_prefabs.emplace_back(funcLoadPrefab("Monkey Room", {"FloorWood", "Monkey1", "Monkey2", "Monkey3"}, {}));
        m_prefabs.emplace_back(funcLoadPrefab("Elephant Room", {"Elefant1", "MonochordBase", "MonochordVib"}, {}));
        m_prefabs.emplace_back(funcLoadPrefab("Cesium Room", {"FloorGravel", "Ceiling", "Cesium"}, {}));
        m_prefabs.emplace_back(funcLoadPrefab("MC Room", {"Ceiling", "gold", "prismarine", "diamond", "iron"}, { lightPurple, lightCyan }));
        m_prefabs.emplace_back(funcLoadPrefab("King Room", {"FloorStars", "King1", "King2", "King3", "King4"}, {}));
        m_prefabs.emplace_back(funcLoadPrefab("Rock Room", {"FloorGravel", "FountainMain", "CeilingCircle", "Water", "Rock1", "Rock2", "Rock3", "Rock4", "WallCircle"}, {}, false));
    }

    // Load starting room
    {
        loadChunk(MAX_WORLD_CHUNK_COUNT/2, MAX_WORLD_CHUNK_COUNT/2);
    }

    // RTAS
    if (d3d->GetRayTracingSupported())
    {
        m_rtasBuilder.FlushAndBuild(d3d, &m_sceneManager.GetScene(), true, m_objectInstances);
    }

    // Skybox
    {
        m_envMap.Init(d3d, &m_heap, L"autumn_field_puresky_4k.hdr", 0);
        m_envMap.InitCubemap(d3d, &m_heap);
        m_skybox.Init(d3d, CUBEMAP_RESO, CUBEMAP_RESO);
        m_skybox.UpdateDescriptorSet(d3d->GetDevice(), m_envMap.GetCubemap(), &m_heap, &m_uploadHeapCBV);
        m_skybox.GenerateIrradianceMap(d3d, &m_heap);
    }

    // Shadow Maps
    {
        m_shadowMapManager.Init(d3d->GetDevice(), &m_heap, &m_uploadHeapCBV);
        m_shadowMapManager.GeneratePoissonSamples(16);
    }

    // Animation
    {
        m_animationManager.Init(d3d, &m_heap);
        m_animationManager.LoadSceneData(d3d, &m_sceneManager.GetScene());
    }

    // GBuffer
    {
        m_gbufferPrePass.Init(d3d, &m_heap, &m_uploadHeapCBV);
        m_gbufferPrePass.LoadSceneData(d3d, &m_sceneManager.GetScene());
    }

    m_texPrimal.Init_Tex2D("Tex Primal", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_texPing.Init_Tex2D("Tex Ping", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_texPong.Init_Tex2D("Tex Pong", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_texOutputRgba8Unorm.Init_Tex2D("Tex Output", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

    m_compileArgs.clear();
    if (Config::GetRender().DepthBufferType == DepthBufferType::eReversed)
        m_compileArgs.emplace_back("-DUSING_REVERSED_Z");

    m_compileArgs.emplace_back("-DBXDF_MODE=" + std::to_string(static_cast<uint32_t>(BxdfMode::ePBR)));
    m_compileArgs.emplace_back("-DMICROFACET_MODEL_TYPE=" + std::to_string(static_cast<uint32_t>(MicrofacetModelType::eGGX_Smith_VNDF)));

    // TODO: Jitter, Area ReSTIR
    m_featFlagsCore = static_cast<FeatFlagsCORE>(eCORE_NEE | eCORE_EnvironmentMap | eCORE_Emission | eCORE_Punctuals | eCORE_NormalMaps | eCORE_AliasTables);
    m_featFlagsAdv = static_cast<FeatFlagsADV>(eADV_RestirDI | eADV_RestirGI | eADV_GdptShiftHalf | eADV_GdptShiftRec | eADV_GdptShiftRecEnv | eADV_HybridShift);
#if RESTIR_TARGET_VISIBILITY_ENABLED
    SetFeatFlag(m_featFlagsAdv, eADV_RestirTargetVisibility, true);
#endif
    AddFeatFlagCompileArgs(m_compileArgs, m_featFlagsCore, m_featFlagsAdv);

    // Lighting Pass
    {
        D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
        InitializeSamplerLinearWrap(&samplers[0], 0);
        InitializeSamplerPointClamp(&samplers[1], 1);

        m_rootSigLighting.AddCbvRange(0, 2);
        m_rootSigLighting.AddSrvRange(0, 14);
        m_rootSigLighting.AddUavRange(0, 1);
        m_rootSigLighting.AddSrvRangeBindless(1);
        m_rootSigLighting.AddSrvRangeBindless(2);
        m_rootSigLighting.AddSrvRangeBindless(3);
        m_rootSigLighting.Init(d3d->GetDevice(), samplers, _countof(samplers));

        m_setLighting.Init(&m_heap);
        m_setLighting.AddBindlessSrv(1);
        m_setLighting.AddCBV(d3d->GetDevice(), 0, sizeof(CbvForward), &m_uploadHeapCBV);
        m_setLighting.AddCBV(d3d->GetDevice(), 0, sizeof(CbvShadowMapSample), &m_uploadHeapCBV);

        V(m_pipelineLighting.InitCompute(d3d->GetDevice(), "Raster/DeferredLightingCS.hlsl", m_rootSigLighting.Get(), m_compileArgs));
    }

    // Bloom
    {
        D3D12_STATIC_SAMPLER_DESC samplers[1] = {};
        InitializeSamplerLinearClamp(&samplers[0], 0);

        m_rootConstantsBloom.Init(0, 0, sizeof(CbvFilterBloom));
        m_rootSigBloom.AddRootConstants(&m_rootConstantsBloom);
        m_rootSigBloom.AddSrvRange(0, 1);
        m_rootSigBloom.AddUavRange(0, 1);
        m_rootSigBloom.Init(d3d->GetDevice(), samplers, _countof(samplers));

        m_setBloomH.Init(&m_heap);
        m_setBloomH.SetHasRootConstants();
        m_setBloomV.Init(&m_heap);
        m_setBloomV.SetHasRootConstants();
        m_setBloomExtract.Init(&m_heap);
        m_setBloomExtract.SetHasRootConstants();

        uint32_t width = Config::GetSystem().RtvWidth;
        uint32_t height = Config::GetSystem().RtvHeight;
        for (uint32_t i = 0; i < MAX_BLOOM_DEPTH; i++)
        {
            m_texBloom[i].Init_Tex2D("Tex Bloom", d3d->GetDevice(), width, height, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

            m_setBloomDown[i].Init(&m_heap);
            m_setBloomDown[i].SetHasRootConstants();
            m_setBloomUp[i].Init(&m_heap);
            m_setBloomUp[i].SetHasRootConstants();

            width /= 2;
            height /= 2;
        }

        V(m_pipelineBloomDownsample.InitCompute(d3d->GetDevice(), "Filters/BloomDownsampleCS.hlsl", m_rootSigBloom.Get(), m_compileArgs));
        V(m_pipelineBloomUpsample.InitCompute(d3d->GetDevice(), "Filters/BloomUpsampleCS.hlsl", m_rootSigBloom.Get(), m_compileArgs));
    }

    // AO
    {
        m_rootSigGTAO.AddCbvRange(0, 1);
        m_rootSigGTAO.AddSrvRange(0, 2);
        m_rootSigGTAO.AddUavRange(0, 1);
        m_rootSigGTAO.Init(d3d->GetDevice());

        m_setGTAO.Init(&m_heap);
        m_setGTAO.AddCBV(d3d->GetDevice(), 0, sizeof(CbvAO), &m_uploadHeapCBV);

        V(m_pipelineGTAO.InitCompute(d3d->GetDevice(), "Compute/GTAOCS.hlsl", m_rootSigGTAO.Get(), m_compileArgs));

        m_texAO.Init_Tex2D("AO", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    }

    // ReSTIR
    {
        D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
        InitializeSamplerLinearClamp(&samplers[0], 0);
        InitializeSamplerLinearWrap(&samplers[1], 1);
        m_rootSigPT.AddCbvRange(SPACE_B_DEFAULT, 2);
        m_rootSigPT.AddSrvRange(SPACE_T_DEFAULT, 17);
        m_rootSigPT.AddUavRange(SPACE_U_DEFAULT, 9);
        m_rootSigPT.AddUavRange(SPACE_U_RESTIR_BAKE, 2);
        m_rootSigPT.AddSrvRangeBindless(SPACE_T_SCENE_TEXTURES);
        m_rootSigPT.Init(d3d->GetDevice(), samplers, _countof(samplers));

        m_setPT.Init(&m_heap);
        m_setPT.AddBindlessSrv(SPACE_T_SCENE_TEXTURES);
        m_setPT.AddCBV       (d3d->GetDevice(), SPACE_B_DEFAULT, sizeof(CbvPathTracingSettings), &m_uploadHeapCBV);
        m_setPT.AddCBV       (d3d->GetDevice(), SPACE_B_DEFAULT, sizeof(CbvRestirSettings), &m_uploadHeapCBV);

        m_texDummy.Init_Tex2D("Dummy Tex (Unused)", d3d->GetDevice(), 1, 1, 1, DXGI_FORMAT_R8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirDiBake.Init_Tex2D("ReSTIR DI (Baked)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirGiBake.Init_Tex2D("ReSTIR GI (Baked)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

        m_restirManager.Init(d3d->GetDevice(), false);
    }

    // Accum
    {
        m_rootConstantsAccum.Init(0, 0, sizeof(CbvAccumulate));

        m_rootSigAccum.AddRootConstants(&m_rootConstantsAccum);
        m_rootSigAccum.AddSrvRange(0, 7);
        m_rootSigAccum.AddUavRange(0, 1);
        m_rootSigAccum.Init(d3d->GetDevice());

        m_setAccumDI.Init(&m_heap);
        m_setAccumDI.SetHasRootConstants();
        m_setAccumGI.Init(&m_heap);
        m_setAccumGI.SetHasRootConstants();

        V(m_pipelineAccum.InitCompute(d3d->GetDevice(), "Compute/TemporalAccumulateCS.hlsl", m_rootSigAccum.Get(), m_compileArgs));

        m_texRestirDiAccumPrev.Init_Tex2D("ReSTIR DI (Accum Prev)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirDiAccum.Init_Tex2D("ReSTIR DI (Accum)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirGiAccumPrev.Init_Tex2D("ReSTIR GI (Accum Prev)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirGiAccum.Init_Tex2D("ReSTIR GI (Accum)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texGBufferMatIdxPrev.Init_Tex2D("GBuffer Material Idx (Prev)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, GBUFFER_FORMAT_MAT_IDX);
        m_texGBufferDepthPrev.Init_Tex2D("GBuffer Depth (Prev)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, GBUFFER_FORMAT_DEPTH_SRV);
    }

    // Light Sampling Distribution
    {
        float envMapScale = 1.0f;
        float emissionScale = 0.0f;
        float punctualsScale = 1.0f;

        LsdConfig lsdConfig;
        lsdConfig.UseAliasTables = true;
        lsdConfig.EnvMapScale = envMapScale;
        lsdConfig.EmissiveScale = emissionScale;
        lsdConfig.PunctualScale = punctualsScale;
        m_lightImportanceSampler.Build(d3d, &m_heap, m_envMap.GetEA(), &m_sceneManager.GetScene(), lsdConfig);

        m_lsdBasePunctuals = m_lightImportanceSampler.GetLsdBasePunctuals();
        m_lsdBaseEmissives = m_lightImportanceSampler.GetLsdBaseEmissives();
        m_lsdCount = m_lightImportanceSampler.GetLsdCount();
    }

    // A-Trous
    {
        m_rootConstantsATrous.Init(0, 0, sizeof(CbvFilterATrous));
        m_rootSigATrous.AddRootConstants(&m_rootConstantsATrous);
        m_rootSigATrous.AddSrvRange(0, 3);
        m_rootSigATrous.AddUavRange(0, 1);
        m_rootSigATrous.Init(d3d->GetDevice());

        m_setATrousFirstDI.Init(&m_heap);
        m_setATrousFirstDI.SetHasRootConstants();
        m_setATrousFirstGI.Init(&m_heap);
        m_setATrousFirstGI.SetHasRootConstants();

        for (uint32_t i = 1; i < MAX_A_TROUS_ITERATIONS; i++)
        {
            m_setATrousAncillary[i].Init(&m_heap);
            m_setATrousAncillary[i].SetHasRootConstants();
        }

        V(m_pipelineATrous.InitCompute(d3d->GetDevice(), "Filters/ATrousCS.hlsl", m_rootSigATrous.Get(), m_compileArgs));
    }

    // Post-Processing
    {
        m_rootSigPostProcess.AddCbvRange(0, 1);
        m_rootSigPostProcess.AddSrvRange(0, 2);
        m_rootSigPostProcess.AddUavRange(0, 1);
        m_rootSigPostProcess.Init(d3d->GetDevice());

        m_setPostProcess.Init(&m_heap);
        m_setPostProcess.AddCBV(d3d->GetDevice(), 0, sizeof(CbvPostProcessing), &m_uploadHeapCBV);
        m_setPostProcess.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_texOutputRgba8Unorm, m_texOutputRgba8Unorm.GetDesc().Format);

        V(m_pipelinePostProcess.InitCompute(d3d->GetDevice(), "Raster/PostProcessCS.hlsl", m_rootSigPostProcess.Get(), m_compileArgs));
    }

    // BRDF Integration Map
    {
        UploadHeap uploadHeap;

        const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
        const auto cmdList = cmdListPtr.Get();
        {
            const std::wstring brdfIntPath = FileHelper::GetAssetTextureFullPath(L"BrdfIntMap.dds");

            ScratchImage scratch;
            m_brdfIntMap = TextureLoader::LoadTexture2D(d3d->GetDevice(), brdfIntPath.c_str(), scratch, D3D12_RESOURCE_FLAG_NONE, false);
            uploadHeap.Init(d3d->GetDevice(), m_brdfIntMap.GetIntermediateSize());

            TextureLoader::UploadTexture(cmdList, &uploadHeap, scratch, &m_brdfIntMap);
        }
        V(cmdList->Close());
        d3d->ExecuteCommandList(cmdList);
        d3d->Flush();
    }

    {
        m_shadowMapManager.LoadSceneData(d3d, &m_heap, &m_sceneManager.GetScene());

        m_setLighting.SetUAV_Tex2D  (d3d->GetDevice(), 0, 0, &m_texPrimal, m_texPrimal.GetDesc().Format);

        m_setGTAO.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
        m_setGTAO.SetSRV_Tex2D(d3d->GetDevice(), 0, 1, m_gbufferPrePass.GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
        m_setGTAO.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_texAO, m_texAO.GetDesc().Format);

        m_setAccumDI.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &m_texRestirDiBake, m_texRestirDiBake.GetDesc().Format);
        m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 1, m_gbufferPrePass.GetGBufferMv(), GBUFFER_FORMAT_MV);
        m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 2, m_gbufferPrePass.GetGBufferMaterialIdx(), GBUFFER_FORMAT_MAT_IDX);
        m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 3, &m_texGBufferMatIdxPrev, m_texGBufferMatIdxPrev.GetDesc().Format);
        m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 4, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
        m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 5, &m_texGBufferDepthPrev, m_texGBufferDepthPrev.GetDesc().Format);
        m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 6, &m_texRestirDiAccumPrev, m_texRestirDiAccumPrev.GetDesc().Format);
        m_setAccumDI.SetUAV_Tex2D  (d3d->GetDevice(), 0, 0, &m_texRestirDiAccum, m_texRestirDiAccum.GetDesc().Format);

        m_setAccumGI.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &m_texRestirGiBake, m_texRestirGiBake.GetDesc().Format);
        m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 1, m_gbufferPrePass.GetGBufferMv(), GBUFFER_FORMAT_MV);
        m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 2, m_gbufferPrePass.GetGBufferMaterialIdx(), GBUFFER_FORMAT_MAT_IDX);
        m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 3, &m_texGBufferMatIdxPrev, m_texGBufferMatIdxPrev.GetDesc().Format);
        m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 4, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
        m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 5, &m_texGBufferDepthPrev, m_texGBufferDepthPrev.GetDesc().Format);
        m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 6, &m_texRestirGiAccumPrev, m_texRestirGiAccumPrev.GetDesc().Format);
        m_setAccumGI.SetUAV_Tex2D  (d3d->GetDevice(), 0, 0, &m_texRestirGiAccum, m_texRestirGiAccum.GetDesc().Format);

        m_setATrousFirstDI.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &m_texRestirDiAccum, m_texRestirDiAccum.GetDesc().Format);
        m_setATrousFirstDI.SetSRV_Tex2D(d3d->GetDevice(), 0, 1, m_gbufferPrePass.GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
        m_setATrousFirstDI.SetSRV_Tex2D(d3d->GetDevice(), 0, 2, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
        m_setATrousFirstDI.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_texPong, m_texPong.GetDesc().Format);

        m_setATrousFirstGI.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &m_texRestirGiAccum, m_texRestirGiAccum.GetDesc().Format);
        m_setATrousFirstGI.SetSRV_Tex2D(d3d->GetDevice(), 0, 1, m_gbufferPrePass.GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
        m_setATrousFirstGI.SetSRV_Tex2D(d3d->GetDevice(), 0, 2, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
        m_setATrousFirstGI.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_texPong, m_texPong.GetDesc().Format);

        for (uint32_t i = 1; i < MAX_A_TROUS_ITERATIONS; i++)
        {
            D12Resource* src = i % 2 == 0 ? &m_texPing : &m_texPong;
            D12Resource* dst = i % 2 == 0 ? &m_texPong : &m_texPing;

            m_setATrousAncillary[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 0, src, src->GetDesc().Format);
            m_setATrousAncillary[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 1, m_gbufferPrePass.GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
            m_setATrousAncillary[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 2, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);

            m_setATrousAncillary[i].SetUAV_Tex2D(d3d->GetDevice(), 0, 0, dst, dst->GetDesc().Format);
        }

        // PT
        {
            m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 0, &m_texDummy, m_texDummy.GetDesc().Format);
            m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 1, &m_texDummy, m_texDummy.GetDesc().Format);
            m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 2, &m_texDummy, m_texDummy.GetDesc().Format);
            m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 3, &m_texDummy, m_texDummy.GetDesc().Format);
            m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 4, &m_texDummy, m_texDummy.GetDesc().Format);
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 5, m_restirManager.GetReservoirBufferDI(), m_restirManager.GetNumReservoirsDI(), sizeof(ReservoirDI));
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 6, m_restirManager.GetReservoirBufferGI(), m_restirManager.GetNumReservoirsGI(), sizeof(ReservoirGI));
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 7, m_restirManager.GetReservoirBufferPT(), m_restirManager.GetNumReservoirsPT(), sizeof(ReservoirPT));
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 8, m_restirManager.GetContextsBuffer(), m_restirManager.GetNumContexts(), sizeof(ContextSSPoint));
            m_setPT.SetUAV_Tex2D(d3d->GetDevice(), SPACE_U_RESTIR_BAKE, 0, &m_texRestirDiBake, m_texRestirDiBake.GetDesc().Format);
            m_setPT.SetUAV_Tex2D(d3d->GetDevice(), SPACE_U_RESTIR_BAKE, 1, &m_texRestirGiBake, m_texRestirGiBake.GetDesc().Format);

            D12Resource* vertexBuffer = m_sceneManager.GetScene().CPU.IsAnimationInScene && m_animationEnabled ? &m_sceneManager.GetScene().GPU.MegaBufferVertexSkinned : &m_sceneManager.GetScene().GPU.MegaBufferVertexBind;

            m_setPT.SetSRV_RTAS  (d3d->GetDevice(), SPACE_T_DEFAULT, 0, m_rtasBuilder.GetRtasResource());
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 1, vertexBuffer, m_sceneManager.GetScene().CPU.MegaBufferVertexCount, sizeof(Vertex));
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 2, &m_sceneManager.GetScene().GPU.MegaBufferIndex, m_sceneManager.GetScene().CPU.MegaBufferIndexCount, sizeof(uint32_t));
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 3, &m_sceneManager.GetScene().GPU.MegaBufferInstanceData, m_sceneManager.GetScene().CPU.ObjectCount, sizeof(InstanceData));
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 4, &m_sceneManager.GetScene().GPU.MegaBufferMaterials, m_sceneManager.GetScene().CPU.MegaBufferMaterialsCount, sizeof(Material));
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 5, &m_sceneManager.GetScene().GPU.MegaBufferPunctualLights, m_sceneManager.GetScene().CPU.MegaBufferPunctualLightsCount, sizeof(PunctualLight));

            m_setPT.SetSRV_Tex2D (d3d->GetDevice(), SPACE_T_DEFAULT, 6, m_envMap.GetEA(), m_envMap.GetEA()->GetDesc().Format);

            const size_t lsdStride = m_lightImportanceSampler.IsLsdAliasTable() ? sizeof(AliasEntry) : sizeof(ProbabilityDistributionSample);

            m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 7, m_lightImportanceSampler.GetEnvMapPdf(), m_lightImportanceSampler.GetEnvMapPdf()->GetDesc().Format);
            m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 8, m_lightImportanceSampler.GetEnvMapCdfConditional(), m_lightImportanceSampler.GetEnvMapCdfConditional()->GetDesc().Format);
            m_setPT.SetSRV_Tex1D(d3d->GetDevice(), SPACE_T_DEFAULT, 9, m_lightImportanceSampler.GetEnvMapCdfMarginal(), m_lightImportanceSampler.GetEnvMapCdfMarginal()->GetDesc().Format);
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 10, m_lightImportanceSampler.GetEmissiveToInstanceMap(), m_lightImportanceSampler.GetMaxEmissiveCount(), sizeof(uint32_t));
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 11, m_lightImportanceSampler.GetInstanceToEmissiveMap(), m_sceneManager.GetScene().CPU.ObjectCount, sizeof(int32_t));
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 12, m_lightImportanceSampler.GetLightsCdf(), m_lightImportanceSampler.GetMaxLsdCount(), lsdStride);

            m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 13, m_gbufferPrePass.GetGBufferMaterialIdx(), m_gbufferPrePass.GetGBufferMaterialIdx()->GetDesc().Format);
            m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 14, m_gbufferPrePass.GetGBufferNormalsUv(), m_gbufferPrePass.GetGBufferNormalsUv()->GetDesc().Format);
            m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 15, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
            m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 16, m_gbufferPrePass.GetGBufferMv(), m_gbufferPrePass.GetGBufferMv()->GetDesc().Format);
        }

        m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 0, &m_sceneManager.GetScene().GPU.MegaBufferMaterials, m_sceneManager.GetScene().CPU.MegaBufferMaterialsCount, sizeof(Material));
        m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 1, &m_sceneManager.GetScene().GPU.MegaBufferPunctualLights, m_sceneManager.GetScene().CPU.MegaBufferPunctualLightsCount, sizeof(PunctualLight));
        m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 2, m_shadowMapManager.GetShadowMapPuncInfo(), m_sceneManager.GetScene().CPU.MegaBufferPunctualLightsCount, sizeof(ShadowMapPuncInfo));
        m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 3, &m_brdfIntMap, m_brdfIntMap.GetDesc().Format);
        m_setLighting.SetSRV_Cubemap(d3d->GetDevice(), 0, 4, m_envMap.GetCubemap(), m_envMap.GetCubemap()->GetDesc().Format);
        m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 5, m_shadowMapManager.GetShadowMapDir(), SHADOW_MAP_FORMAT_DEPTH_SRV);
        m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 6, m_gbufferPrePass.GetGBufferMaterialIdx(), GBUFFER_FORMAT_MAT_IDX);
        m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 7, m_gbufferPrePass.GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
        m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 8, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
        m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 9, m_gbufferPrePass.GetGBufferMv(), GBUFFER_FORMAT_MV);
        m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 10, &m_texAO, m_texAO.GetDesc().Format);
        m_setLighting.SetSRV_Cubemap(d3d->GetDevice(), 0, 11, m_skybox.GetIrradianceMap(), m_skybox.GetIrradianceMap()->GetDesc().Format);
        m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 12, &m_texRestirDiAccum, m_texRestirDiAccum.GetDesc().Format);
        m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 13, &m_texRestirGiAccum, m_texRestirGiAccum.GetDesc().Format);
    }
}

void TcdProject::Update(D3D* d3d, TimeArgs timeArgs)
{
    const double deltaTime_s = timeArgs.ElapsedTime_ms / 1000.0f;
    if (m_cameraController.UpdateCamera(deltaTime_s) || m_cameraDirty)
    {
        m_V = m_cameraController.GetViewMatrix();
        m_InvV = XMMatrixInverse(nullptr, m_V);
        m_cameraDirty = false;

        const XMMATRIX VP = m_V * m_P;
        m_cameraController.GetCamera().UpdateFrustum(VP);
    }

    if (!m_chunkLoadingFrozen)
    {
        if (loadChunksInCameraRange(&m_cameraController.GetCamera()))
        {
            m_shadowMapManager.MarkMatricesDirty();

            m_lsdDirty = true;
            m_lightImportanceSampler.MarkSceneDataDirty();

            if (m_punctualLights.size() > 0)
                m_sceneManager.UpdatePunctualLights(d3d, m_punctualLights);
            m_shadowMapManager.LoadSceneData(d3d, &m_heap, &m_sceneManager.GetScene());

            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 5, &m_sceneManager.GetScene().GPU.MegaBufferPunctualLights, m_sceneManager.GetScene().CPU.MegaBufferPunctualLightsCount, sizeof(PunctualLight));
            m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 1, &m_sceneManager.GetScene().GPU.MegaBufferPunctualLights, m_sceneManager.GetScene().CPU.MegaBufferPunctualLightsCount, sizeof(PunctualLight));
            m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 2, m_shadowMapManager.GetShadowMapPuncInfo(), m_sceneManager.GetScene().CPU.MegaBufferPunctualLightsCount, sizeof(ShadowMapPuncInfo));

            if (d3d->GetRayTracingSupported())
            {
                m_sceneManager.UpdateInstanceData(d3d, m_objectInstances);
                m_rtasBuilder.FlushAndBuild(d3d, &m_sceneManager.GetScene(), true, m_objectInstances);

                m_setPT.SetSRV_RTAS  (d3d->GetDevice(), SPACE_T_DEFAULT, 0, m_rtasBuilder.GetRtasResource());
                m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 3, &m_sceneManager.GetScene().GPU.MegaBufferInstanceData, m_objectInstances.size(), sizeof(InstanceData));
            }
        }
    }

    if (!m_lightImportanceSampler.IsInitialized() || m_lsdDirty)
    {
        float envMapScale = 1.0f;
        float emissionScale = 0.0f;
        float punctualsScale = 1.0f;

        LsdConfig lsdConfig;
        lsdConfig.UseAliasTables = true;
        lsdConfig.EnvMapScale = envMapScale;
        lsdConfig.EmissiveScale = emissionScale;
        lsdConfig.PunctualScale = punctualsScale;
        m_lightImportanceSampler.Build(d3d, &m_heap, m_envMap.GetEA(), &m_sceneManager.GetScene(), lsdConfig);

        m_lsdBasePunctuals = m_lightImportanceSampler.GetLsdBasePunctuals();
        m_lsdBaseEmissives = m_lightImportanceSampler.GetLsdBaseEmissives();
        m_lsdCount = m_lightImportanceSampler.GetLsdCount();

        const size_t lsdStride = m_lightImportanceSampler.IsLsdAliasTable() ? sizeof(AliasEntry) : sizeof(ProbabilityDistributionSample);
        m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 7, m_lightImportanceSampler.GetEnvMapPdf(), m_lightImportanceSampler.GetEnvMapPdf()->GetDesc().Format);
        m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 8, m_lightImportanceSampler.GetEnvMapCdfConditional(), m_lightImportanceSampler.GetEnvMapCdfConditional()->GetDesc().Format);
        m_setPT.SetSRV_Tex1D(d3d->GetDevice(), SPACE_T_DEFAULT, 9, m_lightImportanceSampler.GetEnvMapCdfMarginal(), m_lightImportanceSampler.GetEnvMapCdfMarginal()->GetDesc().Format);
        m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 10, m_lightImportanceSampler.GetEmissiveToInstanceMap(), m_lightImportanceSampler.GetMaxEmissiveCount(), sizeof(uint32_t));
        m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 11, m_lightImportanceSampler.GetInstanceToEmissiveMap(), m_sceneManager.GetScene().CPU.ObjectCount, sizeof(int32_t));
        m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 12, m_lightImportanceSampler.GetLightsCdf(), m_lightImportanceSampler.GetMaxLsdCount(), lsdStride);

        m_lsdDirty = false;
    }

    if (m_sceneManager.GetScene().CPU.IsAnimationInScene && m_animationEnabled)
        m_animationManager.Update(deltaTime_s);
}

void TcdProject::Render(D3D* d3d, ID3D12GraphicsCommandList* cmdList)
{
    GPU_SCOPE(cmdList, "Forward Backend");

    // Animation
    if (m_sceneManager.GetScene().CPU.IsAnimationInScene && m_animationEnabled)
    {
        m_animationManager.Skin(cmdList, &m_sceneManager.GetScene(), &m_heap, m_animType);
    }

    m_heap.Bind(cmdList);

    XMMATRIX P = m_P;

    D12Resource* vertexBuffer = m_sceneManager.GetScene().CPU.IsAnimationInScene && m_animationEnabled ? &m_sceneManager.GetScene().GPU.MegaBufferVertexSkinned : &m_sceneManager.GetScene().GPU.MegaBufferVertexBind;

    D3D12_VERTEX_BUFFER_VIEW viewV;
    D3D12_INDEX_BUFFER_VIEW viewI;
    VertexIndexBuffersToViews(vertexBuffer, &m_sceneManager.GetScene().GPU.MegaBufferIndex,
                              m_sceneManager.GetScene().CPU.MegaBufferVertexCount, sizeof(Vertex), m_sceneManager.GetScene().CPU.MegaBufferIndexCount,
                              viewV, viewI);

    vertexBuffer->Transition(cmdList, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
    m_sceneManager.GetScene().GPU.MegaBufferIndex.Transition(cmdList, D3D12_RESOURCE_STATE_INDEX_BUFFER);

    cmdList->IASetVertexBuffers(0, 1, &viewV);
    cmdList->IASetIndexBuffer(&viewI);
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const bool isRayTracingEnabledDI = d3d->GetRayTracingSupported() && m_rasterConfig.FlagEnabledRayTracedDI;
    const bool isRayTracingEnabledGI = d3d->GetRayTracingSupported() && m_rasterConfig.FlagEnabledRayTracedGI;
    const bool isRayTracingEnabled = isRayTracingEnabledDI || isRayTracingEnabledGI;

    // Update RTAS
    if (m_sceneManager.GetScene().CPU.IsAnimationInScene && m_animationEnabled)
    {
        ComPtr<ID3D12GraphicsCommandList4> cmdList4;
        V(cmdList->QueryInterface(IID_PPV_ARGS(&cmdList4)));
        m_rtasBuilder.Update(cmdList4.Get(), &m_sceneManager.GetScene());
    }

    // Jitter
    XMFLOAT2 frameJitter = XMFLOAT2(0,0);
    if (false) // TODO
    {
        RngInfo rngInfo = InitializeRngInfo(hlsl::uint2(0,0), 0, m_frameIdx, 1205);
        frameJitter = XMFLOAT2(Rand01(rngInfo) - 0.5f, Rand01(rngInfo) - 0.5f);

        P = ApplyProjectionJitter(P, frameJitter, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);
    }

    // Sort objects
    {
        if (m_renderOrder.size() != m_objectInstances.size())
        {
            m_renderOrder.resize(m_objectInstances.size());
            std::iota(m_renderOrder.begin(), m_renderOrder.end(), 0);
        }

        const XMFLOAT3 cameraPos = m_cameraController.GetCamera().GetPosition();

        std::ranges::sort(m_renderOrder,
                          [&](const int a, const int b)
                          {
                              const XMFLOAT3& pa = m_objectInstances[a].Transform.Position;
                              const XMFLOAT3& pb = m_objectInstances[b].Transform.Position;

                              const XMFLOAT3 da = {
                                  pa.x - cameraPos.x,
                                  pa.y - cameraPos.y,
                                  pa.z - cameraPos.z
                              };

                              const XMFLOAT3 db = {
                                  pb.x - cameraPos.x,
                                  pb.y - cameraPos.y,
                                  pb.z - cameraPos.z
                              };

                              const float distA = da.x * da.x + da.y * da.y + da.z * da.z;
                              const float distB = db.x * db.x + db.y * db.y + db.z * db.z;

                              return distA < distB;
                          });
    }

    // GBuffers Pass
    {
        GBufferPrePassConfig config{};
        config.FrameIndex = m_frameIdx;
        config.IsJitterEnabled = false;
        config.IsAnimationEnabled = m_sceneManager.GetScene().CPU.IsAnimationInScene && m_animationEnabled;
        config.JitterSeed = 1205;
        config.Camera = &m_cameraController.GetCamera();
        config.P = m_P;
        config.V = m_V;
        config.ObjectInstances = m_objectInstances;

        m_gbufferPrePass.Render(cmdList, &m_heap, &m_sceneManager.GetScene(), config, &m_renderOrder, &m_objectInstanceIsTombstoned);
    }

    // Shadow Map
    if (m_rasterConfig.FlagEnabledShadowMaps && !isRayTracingEnabledDI)
    {
        ShadowMapConfig config;
        config.Width = m_rasterConfig.SmWidth;
        config.Height = m_rasterConfig.SmHeight;
        config.CascadeCount = m_rasterConfig.SmCascadeCount;
        config.Near = m_rasterConfig.SmNear;
        config.Far = m_rasterConfig.SmFar;
        config.DirDist = m_rasterConfig.SmDirDist;
        config.DirLightDir = m_dirLightDir;
        config.IsAnimationEnabled = m_sceneManager.GetScene().CPU.IsAnimationInScene && m_animationEnabled;
        config.Camera = &m_cameraController.GetCamera();
        config.RenderOrder = m_renderOrder;
        config.ObjectInstances = m_objectInstances;
        config.Tombstones = m_objectInstanceIsTombstoned;
        m_shadowMapManager.Render(d3d, cmdList, &m_heap, &m_sceneManager.GetScene(), config);
    }

    // AO Pass
    if (m_rasterConfig.FlagEnabledAmbientOcclusion && !isRayTracingEnabledGI)
    {
        cmdList->SetComputeRootSignature(m_rootSigGTAO.Get());
        cmdList->SetPipelineState(m_pipelineGTAO.GetPSO());

        CbvAO cbv{};
        XMStoreFloat4x4(&cbv.InvV, m_InvV);
        XMStoreFloat4x4(&cbv.InvP, m_InvP);
        XMStoreFloat4x4(&cbv.V, m_V);
        XMStoreFloat4x4(&cbv.P, P);
        cbv.NumPhiSamples = m_rasterConfig.AoPhiSamples;
        cbv.NumHemiSamples = m_rasterConfig.AoHemiSamples;
        cbv.HemiRadius = m_rasterConfig.AoHemiRadius;
        cbv.FrameIdx = m_frameIdx;
        m_setGTAO.UpdateCBV(0, 0, &cbv);

        m_texAO.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        m_setGTAO.TransitionAllSRVToShaderResource(cmdList);
        m_setGTAO.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, m_texAO.GetDesc().Width, m_texAO.GetDesc().Height);
    }

    // ReSTIR Pass
    if (isRayTracingEnabled)
    {
        RestirConfig config{};
        config.EnabledDI = isRayTracingEnabledDI;
        config.EnabledGI = isRayTracingEnabledGI;
        config.EnabledSpatial = m_rasterConfig.RestirSpatialEnabled;
        config.EnabledTemporal = m_rasterConfig.RestirTemporalEnabled;
        config.ClearBuffers = m_rasterConfig.RestirClearBuffers;

        m_rasterConfig.RestirClearBuffers = false;

        m_restirBuffersDirty |= m_prevRestirDiEnabled != isRayTracingEnabledDI;
        m_restirBuffersDirty |= m_prevRestirGiEnabled != isRayTracingEnabledGI;
        m_prevRestirDiEnabled = isRayTracingEnabledDI;
        m_prevRestirGiEnabled = isRayTracingEnabledGI;

        if (m_restirBuffersDirty)
        {
            d3d->Flush();

            m_restirManager.UpdateBuffersAndPipelines(d3d->GetDevice(), &m_rootSigPT, m_compileArgs, config);

            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 5, m_restirManager.GetReservoirBufferDI(), m_restirManager.GetNumReservoirsDI(), sizeof(ReservoirDI));
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 6, m_restirManager.GetReservoirBufferGI(), m_restirManager.GetNumReservoirsGI(), sizeof(ReservoirGI));
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 7, m_restirManager.GetReservoirBufferPT(), m_restirManager.GetNumReservoirsPT(), sizeof(ReservoirPT));
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 8, m_restirManager.GetContextsBuffer(), m_restirManager.GetNumContexts(), sizeof(ContextSSPoint));

            m_rasterConfig.RestirClearBuffers = true;
            m_restirBuffersDirty = false;
        }

        {
            CbvPathTracingSettings settings{};
            settings.FrameIdx = m_frameIdx;
            settings.CameraPositionWorld = m_cameraController.GetCamera().GetPosition();
            XMStoreFloat4x4(&settings.InvV, m_InvV);
            XMStoreFloat4x4(&settings.InvP, m_InvP);

            if (m_pathTracerConfig.TrueRandomSeedMode)
                m_pathTracerConfig.Seed = std::rand();

            settings.Seed = m_pathTracerConfig.Seed;
            settings.MaxRayDepth = m_pathTracerConfig.MaxRayDepth;
            settings.MaxShadowRayDepth = m_pathTracerConfig.MaxShadowRayDepth;
            settings.RussianRouletteMinBounces = m_pathTracerConfig.RussianRouletteMinBounces;
            settings.SPP = m_pathTracerConfig.SPP;
            settings.FireflyThreshold = m_pathTracerConfig.FireFlyThreshold;
            settings.DirectNumSamples = m_pathTracerConfig.DirectNumSamples;

            settings.LsdBasePunctuals = m_lsdBasePunctuals;
            settings.LsdBaseEmissives = m_lsdBaseEmissives;
            settings.LsdCount = m_lsdCount;

            settings.NearPlane = Config::GetRender().NearPlane;
            settings.FarPlane = Config::GetRender().FarPlane;

            if (false) // TODO
            {
                RngInfo rngInfo = InitializeRngInfo(hlsl::uint2(0,0), 0, m_frameIdx, m_pathTracerConfig.Seed);
                settings.JitterPerFrame = XMFLOAT2(Rand01(rngInfo) - 0.5f, Rand01(rngInfo) - 0.5f);
            }
            else
                settings.JitterPerFrame = XMFLOAT2(0,0);

            settings.FrameDimensions = { Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight };
            settings.TexelSize = XMFLOAT2(1.0f / (float)settings.FrameDimensions.x, 1.0f / (float)settings.FrameDimensions.y);
            m_setPT.UpdateCBV(SPACE_B_DEFAULT, 0, &settings);
        }

        {
            CbvRestirSettings settings{};
            settings.TemporalConfidenceCapDI = m_pathTracerConfig.RestirTemporalConfidenceCapDI;
            settings.TemporalConfidenceCapGI = m_pathTracerConfig.RestirTemporalConfidenceCapGI;
            settings.TemporalConfidenceCapPT = m_pathTracerConfig.RestirTemporalConfidenceCapPT;
            settings.GenCandidatesCount = m_pathTracerConfig.RestirGenCandidatesCount;
            settings.TemporalNormalDivThreshold = m_pathTracerConfig.RestirTemporalNormalDivThreshold;
            settings.TemporalDepthDivThreshold = m_pathTracerConfig.RestirTemporalDepthDivThreshold;
            settings.SpatialNormalDivThreshold = m_pathTracerConfig.RestirSpatialNormalDivThreshold;
            settings.SpatialDepthDivThreshold = m_pathTracerConfig.RestirSpatialDepthDivThreshold;
            settings.SpatialNumSamples = m_pathTracerConfig.RestirSpatialNumSamples;
            settings.SpatialConfidenceCapDI = m_pathTracerConfig.RestirSpatialConfidenceCapDI;
            settings.SpatialConfidenceCapGI = m_pathTracerConfig.RestirSpatialConfidenceCapGI;
            settings.SpatialConfidenceCapPT = m_pathTracerConfig.RestirSpatialConfidenceCapPT;
            settings.SpatialRadius = m_pathTracerConfig.RestirSpatialRadius;
            settings.TemporalEnabled = m_rasterConfig.RestirTemporalEnabled;
            settings.SpatialEnabled = m_rasterConfig.RestirSpatialEnabled;
            m_setPT.UpdateCBV(SPACE_B_DEFAULT, 1, &settings);
        }

        cmdList->SetComputeRootSignature(m_rootSigPT.Get());
        m_heap.BindSceneTextures_Compute(cmdList, m_rootSigPT.GetParamIndexSrvBindless(0));
        m_setPT.TransitionAllSRVToShaderResource(cmdList);
        m_setPT.SetDescriptorTables_Compute(cmdList);

        m_restirManager.PrePasses(d3d, cmdList, config);
        m_restirManager.Bake(d3d, cmdList, config);
    }

    // Accumulation Pass (DI)
    if (isRayTracingEnabledDI)
    {
        cmdList->SetComputeRootSignature(m_rootSigAccum.Get());
        cmdList->SetPipelineState(m_pipelineAccum.GetPSO());

        CbvAccumulate cbv;
        cbv.Alpha = m_rasterConfig.RestirDiAccumAlpha;
        cbv.FireflyThreshold = m_rasterConfig.RestirDiAccumFT;
        m_rootConstantsAccum.Bind_Compute(cmdList, &cbv);

        m_texRestirDiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        m_setAccumDI.TransitionAllSRVToShaderResource(cmdList);
        m_setAccumDI.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);

        // Copy Accum (TODO: Ping pong better?)
        {
            m_texRestirDiAccumPrev.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            m_texRestirDiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_texRestirDiAccumPrev.CopyTextureInto(cmdList, m_texRestirDiAccum.GetResource());
        }
    }

    // Accumulation Pass (GI)
    if (isRayTracingEnabledGI)
    {
        cmdList->SetComputeRootSignature(m_rootSigAccum.Get());
        cmdList->SetPipelineState(m_pipelineAccum.GetPSO());

        CbvAccumulate cbv;
        cbv.Alpha = m_rasterConfig.RestirGiAccumAlpha;
        cbv.FireflyThreshold = m_rasterConfig.RestirGiAccumFT;
        m_rootConstantsAccum.Bind_Compute(cmdList, &cbv);

        m_texRestirGiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        m_setAccumGI.TransitionAllSRVToShaderResource(cmdList);
        m_setAccumGI.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);

        // Copy Accum (TODO: Ping pong better?)
        {
            m_texRestirGiAccumPrev.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            m_texRestirGiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_texRestirGiAccumPrev.CopyTextureInto(cmdList, m_texRestirGiAccum.GetResource());
        }
    }

    // Copy gbuffer to prev pass
    if (isRayTracingEnabled)
    {
        m_texGBufferMatIdxPrev.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
        m_gbufferPrePass.GetGBufferMaterialIdx()->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
        m_texGBufferMatIdxPrev.CopyTextureInto(cmdList, m_gbufferPrePass.GetGBufferMaterialIdx()->GetResource());

        m_texGBufferDepthPrev.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
        m_gbufferPrePass.GetGBufferDepth()->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
        m_texGBufferDepthPrev.CopyTextureInto(cmdList, m_gbufferPrePass.GetGBufferDepth()->GetResource());
    }

    // Denoising Pass (DI)
    if (isRayTracingEnabledDI &&
        m_rasterConfig.ATrousNumIterationsDI > 0 &&
        m_rasterConfig.ATrousNumIterationsDI <= MAX_A_TROUS_ITERATIONS &&
        m_rasterConfig.IsATrousEnabled)
    {
        cmdList->SetComputeRootSignature(m_rootSigATrous.Get());
        cmdList->SetPipelineState(m_pipelineATrous.GetPSO());

        CbvFilterATrous cbv{};
        XMStoreFloat4x4(&cbv.InvV, m_InvV);
        XMStoreFloat4x4(&cbv.InvP, m_InvP);
        cbv.PhiC = m_rasterConfig.ATrousPhiCDI;
        cbv.PhiN = m_rasterConfig.ATrousPhiNDI;
        cbv.PhiP = m_rasterConfig.ATrousPhiPDI;

        D12Resource* dst = nullptr;

        for (uint32_t i = 0; i < m_rasterConfig.ATrousNumIterationsDI; i++)
        {
            dst = i % 2 == 0 ? &m_texPong : &m_texPing;

            dst->Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

            cbv.StepWidth = (1u << i);
            m_rootConstantsATrous.Bind_Compute(cmdList, &cbv);

            DescriptorSet& set = i == 0 ? m_setATrousFirstDI : m_setATrousAncillary[i];
            set.TransitionAllSRVToShaderResource(cmdList);
            set.SetDescriptorTables_Compute(cmdList);

            DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);
        }

        if (dst)
        {
            m_texRestirDiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            dst->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_texRestirDiAccum.CopyTextureInto(cmdList, dst->GetResource());
        }
    }

    // Denoising Pass (GI)
    if (isRayTracingEnabledGI &&
        m_rasterConfig.ATrousNumIterationsGI > 0 &&
        m_rasterConfig.ATrousNumIterationsGI <= MAX_A_TROUS_ITERATIONS &&
        m_rasterConfig.IsATrousEnabled)
    {
        cmdList->SetComputeRootSignature(m_rootSigATrous.Get());
        cmdList->SetPipelineState(m_pipelineATrous.GetPSO());

        CbvFilterATrous cbv{};
        XMStoreFloat4x4(&cbv.InvV, m_InvV);
        XMStoreFloat4x4(&cbv.InvP, m_InvP);
        cbv.PhiC = m_rasterConfig.ATrousPhiCGI;
        cbv.PhiN = m_rasterConfig.ATrousPhiNGI;
        cbv.PhiP = m_rasterConfig.ATrousPhiPGI;

        D12Resource* dst = nullptr;

        for (uint32_t i = 0; i < m_rasterConfig.ATrousNumIterationsGI; i++)
        {
            dst = i % 2 == 0 ? &m_texPong : &m_texPing;

            dst->Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

            cbv.StepWidth = (1u << i);
            m_rootConstantsATrous.Bind_Compute(cmdList, &cbv);

            DescriptorSet& set = i == 0 ? m_setATrousFirstGI : m_setATrousAncillary[i];
            set.TransitionAllSRVToShaderResource(cmdList);
            set.SetDescriptorTables_Compute(cmdList);

            DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);
        }

        if (dst)
        {
            m_texRestirGiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            dst->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_texRestirGiAccum.CopyTextureInto(cmdList, dst->GetResource());
        }
    }

    // Lighting Pass
    {
        {
            m_setLighting.TransitionAllSRVToShaderResource(cmdList);

            cmdList->SetComputeRootSignature(m_rootSigLighting.Get());
            cmdList->SetPipelineState(m_pipelineLighting.GetPSO());

            m_heap.BindSceneTextures_Compute(cmdList, m_rootSigLighting.GetParamIndexSrvBindless(0));
            if (m_shadowMapManager.GetHeapBasePoint() != UINT_MAX)
                m_heap.BindBindless_Compute(cmdList, m_shadowMapManager.GetHeapBasePoint(), m_rootSigLighting.GetParamIndexSrvBindless(1));
        }

        const XMFLOAT2 frameDimensions = XMFLOAT2(Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);

        CbvForward settings{};
        settings.CameraPosition = m_cameraController.GetCamera().GetPosition();
        settings.FrameIdx = m_frameIdx;
        settings.DirLightDir = m_dirLightDir;
        settings.MaxCubemapMipMaps = m_envMap.GetCubemap()->GetDesc().MipLevels;
        settings.TexelSize = XMFLOAT2(1.0f / frameDimensions.x, 1.0f / frameDimensions.y);
        settings.JitterPerFrame = frameJitter;
        settings.NearPlane = Config::GetRender().NearPlane;
        settings.FarPlane = Config::GetRender().FarPlane;
        XMStoreFloat4x4(&settings.InvV, XMMatrixInverse(nullptr, m_V));
        XMStoreFloat4x4(&settings.InvP, XMMatrixInverse(nullptr, P));
        settings.Flags = RasterFlags::eNone;
        RasterFlagSet(settings.Flags, RasterFlags::eEnvironmentMap, m_rasterConfig.FlagEnabledEnvironmentMap);
        RasterFlagSet(settings.Flags, RasterFlags::ePunctualLights, m_rasterConfig.FlagEnabledPunctualLights);
        RasterFlagSet(settings.Flags, RasterFlags::eDirectionalLight, m_rasterConfig.FlagEnabledDirectionalLight);
        RasterFlagSet(settings.Flags, RasterFlags::eShadowMaps, m_rasterConfig.FlagEnabledShadowMaps);
        RasterFlagSet(settings.Flags, RasterFlags::eAmbient, m_rasterConfig.FlagEnabledAmbient);
        RasterFlagSet(settings.Flags, RasterFlags::eAmbientOcclusion, m_rasterConfig.FlagEnabledAmbientOcclusion);
        RasterFlagSet(settings.Flags, RasterFlags::eRayTracedDI, isRayTracingEnabledDI);
        RasterFlagSet(settings.Flags, RasterFlags::eRayTracedGI, isRayTracingEnabledGI);
        m_setLighting.UpdateCBV(0, 0, &settings);

        CbvShadowMapSample cbvShadow{};
        XMStoreFloat4x4(&cbvShadow.ShadowMatrices[0], m_shadowMapManager.GetShadowMatrix(0));
        XMFLOAT2 dim = m_shadowMapManager.GetShadowDimensions(0);
        cbvShadow.TexelSize = XMFLOAT2(1.0f / dim.x, 1.0f / dim.y);
        cbvShadow.BiasDepthDistant = m_rasterConfig.SmBiasDepthDistant;
        cbvShadow.BiasDepthPoint = m_rasterConfig.SmBiasDepthPoint;
        cbvShadow.CascadeCount = m_rasterConfig.SmCascadeCount;
        cbvShadow.NormalBiasDistant = m_rasterConfig.SmBiasNormalDistant;
        cbvShadow.NormalBiasPoint = m_rasterConfig.SmBiasNormalPoint;
        cbvShadow.PcfSampleCount = m_rasterConfig.SmPcfCount;
        cbvShadow.PcfRadius = m_rasterConfig.SmPcfRadius;
        auto poissonDisc = m_shadowMapManager.GetPoissonSamples();
        for (uint32_t i = 0; i < POISSON_DISC_COUNT; i++)
        {
            cbvShadow.PoissonDisc[i].x = poissonDisc[i*2+0].x;
            cbvShadow.PoissonDisc[i].y = poissonDisc[i*2+0].y;
            cbvShadow.PoissonDisc[i].z = poissonDisc[i*2+1].x;
            cbvShadow.PoissonDisc[i].w = poissonDisc[i*2+1].y;
        }
        m_setLighting.UpdateCBV(0, 1, &cbvShadow);

        m_setLighting.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, m_texPrimal.GetDesc().Width, m_texPrimal.GetDesc().Height);
    }

    D12Resource* finalHdrOutput = &m_texPrimal;

    // Bloom Pass
    if (m_rasterConfig.IsBloomEnabled)
    {
        cmdList->SetComputeRootSignature(m_rootSigBloom.Get());

        CbvFilterBloom cbv{};
        cbv.Radius = m_rasterConfig.BloomRadius;

        for (int i = 0; i < m_rasterConfig.BloomDownsampleCount; i++)
        {
            D12Resource& src = i == 0 ? m_texPrimal : m_texBloom[i];
            D12Resource& dst = m_texBloom[i+1];

            m_rootConstantsBloom.Bind_Compute(cmdList, &cbv);

            m_setBloomDown[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &src, src.GetDesc().Format);
            m_setBloomDown[i].SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &dst, dst.GetDesc().Format);

            cmdList->SetPipelineState(m_pipelineBloomDownsample.GetPSO());
            dst.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            m_setBloomDown[i].TransitionAllSRVToShaderResource(cmdList);
            m_setBloomDown[i].SetDescriptorTables_Compute(cmdList);

            DispatchOverRegion(cmdList, 16, dst.GetDesc().Width, dst.GetDesc().Height);
        }

        for (int i = static_cast<int>(m_rasterConfig.BloomDownsampleCount); i > 0; i--)
        {
            D12Resource& src = m_texBloom[i];
            D12Resource& dst = m_texBloom[i-1];

            m_rootConstantsBloom.Bind_Compute(cmdList, &cbv);

            m_setBloomUp[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &src, src.GetDesc().Format);
            m_setBloomUp[i].SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &dst, dst.GetDesc().Format);

            cmdList->SetPipelineState(m_pipelineBloomUpsample.GetPSO());
            dst.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            m_setBloomUp[i].TransitionAllSRVToShaderResource(cmdList);
            m_setBloomUp[i].SetDescriptorTables_Compute(cmdList);

            DispatchOverRegion(cmdList, 16, dst.GetDesc().Width, dst.GetDesc().Height);
        }
    }

    // Post-Process
    {
        GPU_SCOPE(cmdList, "Post Process");

        m_texOutputRgba8Unorm.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        cmdList->SetPipelineState(m_pipelinePostProcess.GetPSO());
        cmdList->SetComputeRootSignature(m_rootSigPostProcess.Get());

        if (m_setPostProcess.GetSRV(0, 0) != finalHdrOutput)
        {
            d3d->Flush();
            m_setPostProcess.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, finalHdrOutput, finalHdrOutput->GetDesc().Format);
            m_setPostProcess.SetSRV_Tex2D(d3d->GetDevice(), 0, 1, &m_texBloom[0], m_texBloom[0].GetDesc().Format);
        }

        CbvPostProcessing cbv{};
        cbv.ToneMapWhitePoint = 1.0f;
        cbv.Exposure = 1.0f;
        cbv.BloomBlendFraction = m_rasterConfig.IsBloomEnabled ? 0.2f : 0.0f;
        cbv.PostProcessingEnabled = m_rasterConfig.IsPostProcessingEnabled;
        m_setPostProcess.UpdateCBV(0, 0, &cbv);

        m_setPostProcess.TransitionAllSRVToShaderResource(cmdList);
        m_setPostProcess.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);
    }

    // Copy to RTV
    {
        GPU_SCOPE(cmdList, "Copy Output to RTV");

        m_texOutputRgba8Unorm.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
        d3d->GetRtv()->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);

        d3d->GetRtv()->CopyTextureInto(cmdList, m_texOutputRgba8Unorm.GetResource(), Config::GetSystem().WindowAppGuiWidth);
    }
}

void TcdProject::PostUpdate(D3D* d3d)
{
    m_restirManager.PostUpdate(d3d);

    m_frameIdx++;
}

void TcdProject::RenderGUI()
{
    Gui::BeginWindow("TcdProject", ImVec2(0, 0), ImVec2(Config::GetSystem().WindowAppGuiWidth, Config::GetSystem().RtvHeight));

    ImGui::Checkbox("Animation Enabled", &m_animationEnabled);
    ImGui::Checkbox("Chunk Loading Frozen", &m_chunkLoadingFrozen);

    ImGui::Text("Number of Instances: %zu", m_objectInstances.size());
    ImGui::Text("Number of Tombstones: %zu", m_objectInstanceTombstones.size());
    ImGui::Text("Number of Chunks: %zu", m_chunks.size());

    ImGui::InputFloat3("Dir Light Dir", reinterpret_cast<float*>(&m_dirLightDir));

    ImGui::Text("Skinning Type:");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        static int e = static_cast<int>(m_animType);
        int c = 0;
        for (auto& name : s_animTypeNames)
        {
            if (c != 0)
                ImGui::SameLine();
            ImGui::RadioButton(name, &e, c++);
        }
        m_animType = static_cast<AnimationType>(e);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);
    ImGui::Spacing();

    bool shadowMatricesDirty = false;

    ImGui::Checkbox("Post-Processing Enabled", &m_rasterConfig.IsPostProcessingEnabled);

    ImGui::SeparatorText("Frustum Culling");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        ImGui::Checkbox("Enabled##FrustumCullin", &m_rasterConfig.IsFrustumCullingEnabled);
        ImGui::Checkbox("Frozen##FrustumCullin", &m_rasterConfig.IsFrustumCullingFrozen);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Bloom");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        ImGui::Checkbox("Enabled##Bloom", &m_rasterConfig.IsBloomEnabled);
        GuiUtils::FwInputFloat("Radius##Bloom", &m_rasterConfig.BloomRadius);
        GuiUtils::FwInputUInt("Downsample Count##Bloom", &m_rasterConfig.BloomDownsampleCount);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("GTAO");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        GuiUtils::FwInputUInt("Num Phi Samples##AO", &m_rasterConfig.AoPhiSamples);
        GuiUtils::FwInputUInt("Num Hemi Samples##AO", &m_rasterConfig.AoHemiSamples);
        GuiUtils::FwInputFloat("Hemi Radius##AO", &m_rasterConfig.AoHemiRadius);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Denoising");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        ImGui::Checkbox("Enabled##ATrous", &m_rasterConfig.IsATrousEnabled);
        GuiUtils::FwInputUInt("Num Iterations (DI)##ATrous", &m_rasterConfig.ATrousNumIterationsDI);
        GuiUtils::FwInputFloat("Phi Color (DI)##ATrous", &m_rasterConfig.ATrousPhiCDI);
        GuiUtils::FwInputFloat("Phi Normals (DI)##ATrous", &m_rasterConfig.ATrousPhiNDI);
        GuiUtils::FwInputFloat("Phi Position (DI)##ATrous", &m_rasterConfig.ATrousPhiPDI);
        GuiUtils::FwInputUInt("Num Iterations (GI)##ATrous", &m_rasterConfig.ATrousNumIterationsGI);
        GuiUtils::FwInputFloat("Phi Color (GI)##ATrous", &m_rasterConfig.ATrousPhiCGI);
        GuiUtils::FwInputFloat("Phi Normals (GI)##ATrous", &m_rasterConfig.ATrousPhiNGI);
        GuiUtils::FwInputFloat("Phi Position (GI)##ATrous", &m_rasterConfig.ATrousPhiPGI);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Flags");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        ImGui::Checkbox("Environment Map", &m_rasterConfig.FlagEnabledEnvironmentMap);
        ImGui::Checkbox("PunctualLights", &m_rasterConfig.FlagEnabledPunctualLights);
        ImGui::Checkbox("DirectionalLight", &m_rasterConfig.FlagEnabledDirectionalLight);
        shadowMatricesDirty |= ImGui::Checkbox("ShadowMaps", &m_rasterConfig.FlagEnabledShadowMaps);
        ImGui::Checkbox("Ambient", &m_rasterConfig.FlagEnabledAmbient);
        ImGui::Checkbox("AO", &m_rasterConfig.FlagEnabledAmbientOcclusion);
        ImGui::Checkbox("RayTraced DI", &m_rasterConfig.FlagEnabledRayTracedDI);
        ImGui::Checkbox("RayTraced GI", &m_rasterConfig.FlagEnabledRayTracedGI);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("ReSTIR");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        GuiUtils::FwInputUInt("Num Candidates##ReSTIR", &m_rasterConfig.RestirNumCandidates);
        GuiUtils::FwInputFloat("Accum Alpha (DI)##ReSTIR", &m_rasterConfig.RestirDiAccumAlpha);
        GuiUtils::FwInputFloat("Accum Alpha (GI)##ReSTIR", &m_rasterConfig.RestirGiAccumAlpha);
        GuiUtils::FwInputFloat("Accum FT (DI)##ReSTIR", &m_rasterConfig.RestirDiAccumFT);
        GuiUtils::FwInputFloat("Accum FT (GI)##ReSTIR", &m_rasterConfig.RestirGiAccumFT);
        ImGui::Checkbox("Temporal Enabled##ReSTIR", &m_rasterConfig.RestirTemporalEnabled);
        ImGui::Checkbox("Spatial Enabled##ReSTIR", &m_rasterConfig.RestirSpatialEnabled);
        m_rasterConfig.RestirClearBuffers |= ImGui::Button("Clear Buffers##ReSTIR");
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    if (m_rasterConfig.FlagEnabledShadowMaps)
    {
        ImGui::SeparatorText("Shadow Map");
        ImGui::Indent(IM_GUI_INDENTATION);
        {
            shadowMatricesDirty |= GuiUtils::FwInputUInt("Cascade Count", &m_rasterConfig.SmCascadeCount);

            shadowMatricesDirty |= GuiUtils::FwInputFloat("Width##SM", &m_rasterConfig.SmWidth);
            shadowMatricesDirty |= GuiUtils::FwInputFloat("Height##SM", &m_rasterConfig.SmHeight);
            shadowMatricesDirty |= GuiUtils::FwInputFloat("Near Plane##SM", &m_rasterConfig.SmNear);
            shadowMatricesDirty |= GuiUtils::FwInputFloat("Far Plane##SM", &m_rasterConfig.SmFar);
            shadowMatricesDirty |= GuiUtils::FwInputFloat("Distance##SM", &m_rasterConfig.SmDirDist);

            GuiUtils::FwInputFloat("Depth Bias Distant##SM", &m_rasterConfig.SmBiasDepthDistant, 0, 0, "%f");
            GuiUtils::FwInputFloat("Normal Bias Distant##SM", &m_rasterConfig.SmBiasNormalDistant, 0, 0, "%f");

            GuiUtils::FwInputFloat("Depth Bias Point##SM", &m_rasterConfig.SmBiasDepthPoint, 0, 0, "%f");
            GuiUtils::FwInputFloat("Normal Bias Point##SM", &m_rasterConfig.SmBiasNormalPoint, 0, 0, "%f");

            GuiUtils::FwInputUInt("PCF Count", &m_rasterConfig.SmPcfCount);
            GuiUtils::FwInputFloat("PCF Radius##SM", &m_rasterConfig.SmPcfRadius);
        }
        ImGui::Unindent(IM_GUI_INDENTATION);
    }

    if (shadowMatricesDirty)
        m_shadowMapManager.MarkMatricesDirty();

    Gui::EndWindow();
}

void TcdProject::OnResize(uint32_t width, uint32_t height)
{

}