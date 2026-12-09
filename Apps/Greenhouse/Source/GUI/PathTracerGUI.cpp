#include "System/pch.h"
#include "PathTracer.h"

#include "GreenhouseConfig.h"
#include "Utils/ConstantsCpp.h"

void PathTracer::GUI(GreenhouseConfig* config, bool& frameDirty)
{
#if CHERRY_DEBUG_FEATURES_ENABLED
    m_debugManager.GUI(config->PathTracerConfig, frameDirty);
#endif

    ImGui::SeparatorText("Path Guiding");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        bool isFreeRoam = m_guidingState == PathGuidingState::eFreeRoam;
        if (ImGui::Checkbox("Free Roam Mode", &isFreeRoam))
            m_guidingState = isFreeRoam ? PathGuidingState::eFreeRoam : PathGuidingState::eIdle;

        if (ImGui::Button("Reset Trees"))
            m_guidingState = PathGuidingState::eReset;

        if (ImGui::Button("Run Iteration"))
            m_guidingState = PathGuidingState::eRunPathTrace;
    }
    ImGui::Unindent(IM_GUI_INDENTATION);
}
