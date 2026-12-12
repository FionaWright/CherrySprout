#include "System/pch.h"
#include "PathTracer.h"

#include "GreenhouseConfig.h"
#include "Utils/ConstantsCpp.h"

void PathTracer::GUI(GreenhouseConfig* config, bool& frameDirty)
{
#if CHERRY_DEBUG_FEATURES_ENABLED
    m_debugManager.GUI(config->PathTracerConfig, frameDirty);
#endif

    if (config->PathTracerConfig.FeatFlagEnabledAdv(eADV_PathGuiding))
    {
        ImGui::SeparatorText("Path Guiding");
        ImGui::Indent(IM_GUI_INDENTATION);
        {
            ImGui::Checkbox("Crash on Exception", &m_guidingCrashOnException);

            bool isFreeRoam = m_guidingState == PathGuidingState::eFreeRoam;
            if (ImGui::Checkbox("Free Roam Mode", &isFreeRoam))
                m_guidingState = isFreeRoam ? PathGuidingState::eFreeRoam : PathGuidingState::eIdle;

            bool disableGUI = isFreeRoam || m_guidingState == PathGuidingState::eRunPathTraceMultiple;
            if (disableGUI)
                ImGui::BeginDisabled(true);

            static bool s_dumpOnUpdate = false;
            ImGui::Checkbox("Dump On Update", &s_dumpOnUpdate);

            ImGui::Checkbox("Spatial Update Enabled", &m_isGuidingSpatialUpdateEnabled);
            ImGui::Checkbox("Directional Update Enabled", &m_isGuidingDirUpdateEnabled);

            if (ImGui::Button("Reset Trees"))
                m_guidingState = PathGuidingState::eReset;

            if (ImGui::Button("Run Iteration (Single Sample)"))
            {
                CherryPrint("\n=== Run Guiding Iteration (Single) ===\n");

                if (s_dumpOnUpdate)
                    m_debugManager.Dump();

                m_guidingState = PathGuidingState::eRunPathTrace;
            }

            if (ImGui::Button("Run Iteration (Full Sample)"))
            {
                CherryPrint("\n=== Run Guiding Iteration (Full) ===\n");

                // TODO: Dump
                m_guidingState = PathGuidingState::eScheduleRunPathTraceMultiple;
            }

            if (disableGUI)
                ImGui::EndDisabled();
        }
        ImGui::Unindent(IM_GUI_INDENTATION);
    }
}
