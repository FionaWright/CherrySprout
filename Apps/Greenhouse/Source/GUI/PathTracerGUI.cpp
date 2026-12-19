#include "System/pch.h"
#include "PathTracer.h"

#include "GreenhouseConfig.h"
#include "System/GuiUtils.h"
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

            GuiUtils::FwDragFloat("Alpha", &config->PathTracerConfig.GuidingAlpha, 0.01, 0, 1);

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

            static auto startTime = std::chrono::high_resolution_clock::now();

            if (ImGui::Button("Run Iteration (Full Sample)"))
            {
                CherryPrint("\n=== Run Guiding Iteration (Full) ===\n");

                // TODO: Dump
                m_guidingFrameProgress = 0;
                m_guidingState = PathGuidingState::eScheduleRunPathTraceMultiple;

                startTime = std::chrono::high_resolution_clock::now();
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
            const float fracSample = m_guidingFrameProgress / static_cast<float>(numFramesToRender);
            const float percentSample = 100.0f * fracSample;

            if (m_guidingState == PathGuidingState::eRunPathTraceMultiple)
            {
                ImGui::Text("Sample: %i / %i (%.1f%%)", m_guidingFrameProgress, numFramesToRender, percentSample);

                const auto finishTime = std::chrono::high_resolution_clock::now();
                const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(finishTime - startTime).count();
                const auto estimatedMillis = (millis / fracSample) * (1.0f - fracSample);

                ImGui::Text("Estimated Time Remaining: %.3f s", estimatedMillis / 1000.0f);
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
                auto Rowf = [](const char* label, double bytes, double max)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(label);
                    ImGui::TableNextColumn();

                    double mBytes = (bytes / 1000.0) / 1000.0;
                    double mBytesMax = (max / 1000.0) / 1000.0;
                    ImGui::Text("%.3f MB / %.3f MB", mBytes, mBytesMax);
                };
                auto RowP = [](const char* label, uint32_t value, uint32_t max)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(label);
                    ImGui::TableNextColumn();

                    ImGui::Text("%.3f%%", 100.0f * value / float(max));
                };

                Row("Spatial-Tree Max Depth", m_guidingManager.GetSpatialTreeMaxDepth(), SD_TREE_MAX_DEPTH);
                ImGui::TableNextRow();
                RowP("Spatial-Tree Node", m_guidingManager.GetSdTreeNumNodes(), SD_TREE_MAX_NODES);
                Row("Spatial-Tree Node", m_guidingManager.GetSdTreeNumNodes(), SD_TREE_MAX_NODES);
                Rowf("Spatial-Tree Node (MB)", m_guidingManager.GetSdTreeNumNodes() * sizeof(SdTreeNode), SD_TREE_MAX_NODES * sizeof(SdTreeNode));
                ImGui::TableNextRow();
                RowP("Quad-Tree", m_guidingManager.GetQuadTreeCount(), MAX_QUAD_TREE_COUNT);
                Row("Quad-Tree", m_guidingManager.GetQuadTreeCount(), MAX_QUAD_TREE_COUNT);
                Rowf("Quad-Tree (MB)", m_guidingManager.GetQuadTreeCount() * sizeof(QuadTree), MAX_QUAD_TREE_COUNT * sizeof(QuadTree));
                ImGui::TableNextRow();
                RowP("Quad-Tree Heap", m_guidingManager.GetQuadHeapCount(), QUAD_TREE_HEAP_SIZE);
                Row("Quad-Tree Heap", m_guidingManager.GetQuadHeapCount(), QUAD_TREE_HEAP_SIZE);
                Rowf("Quad-Tree Heap (MB)", m_guidingManager.GetQuadHeapCount() * sizeof(QuadTreeNode), QUAD_TREE_HEAP_SIZE * sizeof(QuadTreeNode));
                ImGui::TableNextRow();
                RowP("Quad-Tree Updates", m_guidingManager.GetQuadTreeUpdateCount(), QUAD_TREE_MAX_UPDATES);
                Row("Quad-Tree Updates", m_guidingManager.GetQuadTreeUpdateCount(), QUAD_TREE_MAX_UPDATES);
                Rowf("Quad-Tree Updates (MB)", m_guidingManager.GetQuadTreeUpdateCount() * sizeof(QuadTreeUpdate), QUAD_TREE_MAX_UPDATES * sizeof(QuadTreeUpdate));

                ImGui::EndTable();
            }
        }
        ImGui::Unindent(IM_GUI_INDENTATION);
    }
}
