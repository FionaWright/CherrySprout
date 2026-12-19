#ifndef H_SCENES_H
#define H_SCENES_H

#include <DirectXMath.h>
#include <string>
#include <vector>

#include "Utils/Constants.h"

using namespace DirectX;

struct SceneConfig
{
    std::string Name;
    std::string Filepath;

    XMFLOAT3 CameraPosition{0, 0, 0};
    XMFLOAT2 CameraPitchYaw{0, PI};
    float SceneScale = 1.0f;
};

inline std::vector<SceneConfig> s_sceneConfigs = {
    {
        .Name = "ShadowTest",
        .Filepath = "Scenes/USD/ShadowTest/ShadowTest.usda",
        .CameraPosition = {0.0, 1.0, -2.75},
        .CameraPitchYaw = {0.0f, 0.0f},
        .SceneScale = 1.0f
    },

    {
        .Name = "Chess",
        .Filepath = "Scenes/USD/OpenChessSet/chess_set.usda",
        .CameraPosition = {-0.276719, 0.445731, -0.879961},
        .CameraPitchYaw = {0.261301, 0.215631},
        .SceneScale = 3.0f
    },

    {
        .Name = "LightTest",
        .Filepath = "Scenes/USD/LightTest/LightTest.usda",
        .CameraPosition = {-0.114393, 0.159540, -0.291603},
        .CameraPitchYaw = {0.251301, 0.375632},
        .SceneScale = 0.1f
    },

    {
        .Name = "Cornell",
        .Filepath = "Scenes/USD/Cornell/Cornell.usda",
        .CameraPosition = {0.093079, 1.183231, -2.560323},
        .CameraPitchYaw = {0.111301, 0.025632},
        .SceneScale = 1.0f
    },

    {
        .Name = "Quad",
        .Filepath = "Scenes/USD/Quad/Quad.usda",
        //.CameraPosition = {1.5, 0.0, 0.0},
        //.CameraPitchYaw = {0.0, -PI/2},
        .CameraPosition = {0.144306, 0.518994, 0.201417},
        .CameraPitchYaw = {0.020000, -0.860796},
        .SceneScale = 1.0f
    },

    {
        .Name = "LightTest2",
        .Filepath = "Scenes/USD/LightTest/LightTest2.usda",
        .CameraPosition = {1.644621, 0.579378, 0.984122},
        .CameraPitchYaw = {0.351301, -2.264367},
        .SceneScale = 0.1f
    },

    {
        .Name = "LightTest3",
        .Filepath = "Scenes/USD/LightTest/LightTest3.usda",
        .CameraPosition = {1.644621, 0.579378, 0.984122},
        .CameraPitchYaw = {0.351301, -2.264367},
        .SceneScale = 0.1f
    },

    {
        .Name = "LightTest4",
        .Filepath = "Scenes/USD/LightTest/LightTest4.usda",
        .CameraPosition = {0.460899, 0.368238, -0.515527},
        .CameraPitchYaw = {0.341301, -0.824368},
        .SceneScale = 0.1f
    },

    {
        .Name = "MC",
        .Filepath = "Scenes/USD/MC/McUsd.usda",
        .CameraPosition = {42.258442, 40.445187, 4.229376},
        .CameraPitchYaw = {0.661301, 4.455630},
        .SceneScale = 0.1f
    },

    {
        .Name = "Sponza",
        .Filepath = "Scenes/USD/GitIgnored/Sponza/Sponza.usda",
        .CameraPosition = {-0.114393, 0.159540, -0.291603},
        .CameraPitchYaw = {0.251301, 0.375632},
    },

    {
        .Name = "Bistro",
        .Filepath = "Scenes/USD/GitIgnored/Bistro/Bistro.usdc",
        .CameraPosition = {-19.381216, 3.343480, 1.085874},
        .CameraPitchYaw = {0.231301, 1.125632},
    },

    {
        .Name = "Attic",
        .Filepath = "Scenes/USD/Attic/Attic-Demo-CCBY.usdc",
        .CameraPosition = {-0.114393, 0.159540, -0.291603},
        .CameraPitchYaw = {0.251301, 0.375632},
    },

    {
        .Name = "Bedroom",
        .Filepath = "Scenes/USD/GitIgnored/Bedroom/Bedroom.usdc",
        .CameraPosition = {-0.114393, 0.159540, -0.291603},
        .CameraPitchYaw = {0.251301, 0.375632},
    },

    {
        .Name = "CityStreet",
        .Filepath = "Scenes/USD/GitIgnored/CityStreet/CityStreet.usda",
        .CameraPosition = {-0.114393, 0.159540, -0.291603},
        .CameraPitchYaw = {0.251301, 0.375632},
    },

    {
        .Name = "Hotel",
        .Filepath = "Scenes/USD/GitIgnored/Hotel/HeartbreakHotel.usda",
        .CameraPosition = {-0.114393, 0.159540, -0.291603},
        .CameraPitchYaw = {0.251301, 0.375632},
    },

    {
        .Name = "GradientTest",
        .Filepath = "Scenes/USD/GradientTest/GradientTest.usda",
        .CameraPosition = {3.669284, 0.876738, 0.891208},
        .CameraPitchYaw = {0.231301, 4.355634},
        .SceneScale = 0.1f
    },

    {
        .Name = "LightTest5",
        .Filepath = "Scenes/USD/LightTest/LightTest5.usda",
        .CameraPosition = {0.668524, 1.753194, -7.441936},
        .CameraPitchYaw = {0.581301, -7.944371},
        .SceneScale = 0.1f
    },

    {
        .Name = "RestirTest",
        .Filepath = "Scenes/USD/LightTest/RestirTest.usdc",
        .CameraPosition = {0.084527, 3.368806, -0.029669},
        .CameraPitchYaw = {1.561300, -7.844365},
        .SceneScale = 0.1f
    },

    {
        .Name = "RestirTestGI",
        .Filepath = "Scenes/USD/LightTest/RestirTestGI.usda",
        .CameraPosition = {1.042621, 0.541313, 0.028015},
        .CameraPitchYaw = {0.061300, -7.874362},
        .SceneScale = 0.1f
    },

    {
        .Name = "SpotTest",
        .Filepath = "Scenes/USD/LightTest/SpotTest.usda",
        .CameraPosition = {1.042621, 0.541313, 0.028015},
        .CameraPitchYaw = {0.061300, -7.874362},
        .SceneScale = 0.1f
    },

    {
        .Name = "RoughTest",
        .Filepath = "Scenes/USD/RoughTest/RoughTest.usdc",
        .CameraPosition = {-0.114393, 0.159540, -0.291603},
        .CameraPitchYaw = {0.251301, 0.375632},
        .SceneScale = 0.1f
    },

    {
        .Name = "Cornell (Punc)",
        .Filepath = "Scenes/USD/Cornell/CornellPunc.usdc",
        .CameraPosition = {0.0, 1.0, -2.75},
        .CameraPitchYaw = {0.0f, 0.0f},
        .SceneScale = 1.0f
    },

    {
        .Name = "SimpleSkin",
        .Filepath = "Scenes/USD/Animation/SimpleSkin/SimpleSkin.usda",
        .CameraPosition = {0.0, 1.0, -2.75},
        .CameraPitchYaw = {0.0f, 0.0f},
        .SceneScale = 1.0f
    },

    {
        .Name = "RiggedFigure",
        .Filepath = "Scenes/USD/Animation/RiggedFigure/RiggedFigure.usda",
        .CameraPosition = {0.0, 1.0, -2.75},
        .CameraPitchYaw = {0.0f, 0.0f},
        .SceneScale = 1.0f
    },

    {
        .Name = "BoxAnimated",
        .Filepath = "Scenes/USD/Animation/BoxAnimated/BoxAnimated.usdc",
        .CameraPosition = {0.0, 1.0, -2.75},
        .CameraPitchYaw = {0.0f, 0.0f},
        .SceneScale = 1.0f
    },

    {
        .Name = "CesiumMan",
        .Filepath = "Scenes/USD/Animation/CesiumMan/CesiumMan.usda",
        .CameraPosition = {0.0, 1.0, -2.75},
        .CameraPitchYaw = {0.0f, 0.0f},
        .SceneScale = 1.0f
    },

    {
        .Name = "Elephant",
        .Filepath = "Scenes/USD/Animation/Elephant/Elephant.usda",
        .CameraPosition = {0.0, 1.0, -2.75},
        .CameraPitchYaw = {0.0f, 0.0f},
        .SceneScale = 10.0f
    },

    {
        .Name = "Cornell Caustic",
        .Filepath = "Scenes/USD/Cornell/CornellCaustic.usdc",
        .CameraPosition = {0.093079, 1.183231, -2.560323},
        .CameraPitchYaw = {0.111301, 0.025632},
        .SceneScale = 1.0f
    },

    {
        .Name = "Glass Teapot",
        .Filepath = "Scenes/USD/GlassTeapot/GlassTeapot.usdc",
        .CameraPosition = {-1.332103, 3.898226, -6.445195},
        .CameraPitchYaw = {0.601301, -0.074370},
        .SceneScale = 0.5f
    },

    {
        .Name = "Glass Sphere",
        .Filepath = "Scenes/USD/GlassTeapot/GlassSphere.usdc",
        .CameraPosition = {-1.332103, 3.898226, -6.445195},
        .CameraPitchYaw = {0.601301, -0.074370},
        .SceneScale = 0.5f
    },

    {
        .Name = "Mirror Test",
        .Filepath = "Scenes/USD/GlassTeapot/MirrorTest.usdc",
        .CameraPosition = {-35.970642, 16.725328, -3.743215},
        .CameraPitchYaw = {0.421301, 1.585631},
        .SceneScale = 0.5f
    },
};

#endif
