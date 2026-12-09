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
        if (ImGui::Button("Reset Trees"))
        {
            m_guidingResetScheduled = true;
        }
    }
    ImGui::Unindent(IM_GUI_INDENTATION);
}
