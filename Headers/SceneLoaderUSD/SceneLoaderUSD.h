#ifndef H_SCENE_LOADER_H
#define H_SCENE_LOADER_H

#include "Scene/SceneCPU.h"

struct SceneLoaderConfig
{
    const char* Path = nullptr;
    float SceneScale = 1.0f;
    bool IsAnimationEnabled = true;
};

extern "C" __declspec(dllexport)
void LoadUSD(SceneLoaderConfig* config, SceneCPU* scene);

extern "C" __declspec(dllexport)
void FreeScene(SceneCPU* scene);

#endif