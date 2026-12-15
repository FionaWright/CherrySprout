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
                m_guidingFrameProgress = 0;
                m_guidingState = PathGuidingState::eScheduleRunPathTraceMultiple;
            }

            if (disableGUI)
                ImGui::EndDisabled();

            if (disableGUI && ImGui::Button("Cancel##PG"))
            {
                m_guidingState = PathGuidingState::eIdle;
            }

            const float percent = 100.0f * m_guidingManager.GetIterationIndex() / 126.0f;
            ImGui::Text("Iteration: %i / %i  (%.1f%%)", m_guidingManager.GetIterationIndex(), 126, percent);

            const uint32_t numFramesToRender = pow(2, m_guidingManager.GetIterationIndex());
            const float percentSample = 100.0f * m_guidingFrameProgress / static_cast<float>(numFramesToRender);

            if (m_guidingState == PathGuidingState::eRunPathTraceMultiple)
            {
                ImGui::Text("Sample: %i / %i (%.1f%%)", m_guidingFrameProgress, numFramesToRender, percentSample);
            }

            if (ImGui::BeginTable("GuidingStats", 2))
            {
                ImGui::TableSetupColumn("Property");
                ImGui::TableSetupColumn("Value");

                auto Row = [](const char* label, uint32_t value, uint32_t max)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(label);
                    ImGui::TableNextColumn();
                    ImGui::Text("%i / %i", value, max);
                };

                Row("Spatial-Tree Node Count", m_guidingManager.GetSdTreeNumNodes(), SD_TREE_MAX_NODES);
                Row("Spatial-Tree Max Depth", m_guidingManager.GetSpatialTreeMaxDepth(), SD_TREE_MAX_DEPTH);
                Row("Quad-Tree Count", m_guidingManager.GetQuadTreeCount(), MAX_QUAD_TREE_COUNT);
                Row("Quad-Tree Heap Node Count", m_guidingManager.GetQuadHeapCount(), QUAD_TREE_HEAP_SIZE);

                ImGui::EndTable();
            }
        }
        ImGui::Unindent(IM_GUI_INDENTATION);
    }
}
