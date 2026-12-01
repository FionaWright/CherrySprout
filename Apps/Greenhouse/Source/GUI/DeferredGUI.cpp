#include "System/pch.h"
#include "Deferred.h"

#include "GreenhouseConfig.h"
#include "System/GuiUtils.h"
#include "Utils/ConstantsCpp.h"

void Deferred::GUI(GreenhouseConfig* config, bool& frameDirty)
{
    bool shadowMatricesDirty = false;

    ImGui::Checkbox("Post-Processing Enabled", &config->RasterConfig.IsPostProcessingEnabled);

    ImGui::SeparatorText("Frustum Culling");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        ImGui::Checkbox("Enabled##FrustumCullin", &config->RasterConfig.IsFrustumCullingEnabled);
        ImGui::Checkbox("Frozen##FrustumCullin", &config->RasterConfig.IsFrustumCullingFrozen);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Bloom");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        ImGui::Checkbox("Enabled##Bloom", &config->RasterConfig.IsBloomEnabled);
        GuiUtils::FwInputFloat("Radius##Bloom", &config->RasterConfig.BloomRadius);
        GuiUtils::FwInputUInt("Downsample Count##Bloom", &config->RasterConfig.BloomDownsampleCount);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("GTAO");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        GuiUtils::FwInputUInt("Num Phi Samples##AO", &config->RasterConfig.AoPhiSamples);
        GuiUtils::FwInputUInt("Num Hemi Samples##AO", &config->RasterConfig.AoHemiSamples);
        GuiUtils::FwInputFloat("Hemi Radius##AO", &config->RasterConfig.AoHemiRadius);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Denoising");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        ImGui::Checkbox("Enabled##ATrous", &config->RasterConfig.IsATrousEnabled);
        GuiUtils::FwInputUInt("Num Iterations (DI)##ATrous", &config->RasterConfig.ATrousNumIterationsDI);
        GuiUtils::FwInputFloat("Phi Color (DI)##ATrous", &config->RasterConfig.ATrousPhiCDI);
        GuiUtils::FwInputFloat("Phi Normals (DI)##ATrous", &config->RasterConfig.ATrousPhiNDI);
        GuiUtils::FwInputFloat("Phi Position (DI)##ATrous", &config->RasterConfig.ATrousPhiPDI);
        GuiUtils::FwInputUInt("Num Iterations (GI)##ATrous", &config->RasterConfig.ATrousNumIterationsGI);
        GuiUtils::FwInputFloat("Phi Color (GI)##ATrous", &config->RasterConfig.ATrousPhiCGI);
        GuiUtils::FwInputFloat("Phi Normals (GI)##ATrous", &config->RasterConfig.ATrousPhiNGI);
        GuiUtils::FwInputFloat("Phi Position (GI)##ATrous", &config->RasterConfig.ATrousPhiPGI);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Flags");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        ImGui::Checkbox("Environment Map", &config->RasterConfig.FlagEnabledEnvironmentMap);
        ImGui::Checkbox("PunctualLights", &config->RasterConfig.FlagEnabledPunctualLights);
        ImGui::Checkbox("DirectionalLight", &config->RasterConfig.FlagEnabledDirectionalLight);
        shadowMatricesDirty |= ImGui::Checkbox("ShadowMaps", &config->RasterConfig.FlagEnabledShadowMaps);
        ImGui::Checkbox("Ambient", &config->RasterConfig.FlagEnabledAmbient);
        ImGui::Checkbox("AO", &config->RasterConfig.FlagEnabledAmbientOcclusion);
        ImGui::Checkbox("RayTraced DI", &config->RasterConfig.FlagEnabledRayTracedDI);
        ImGui::Checkbox("RayTraced GI", &config->RasterConfig.FlagEnabledRayTracedGI);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("ReSTIR");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        GuiUtils::FwInputUInt("Num Candidates##ReSTIR", &config->RasterConfig.RestirNumCandidates);
        ImGui::Checkbox("Temporal Enabled##ReSTIR", &config->RasterConfig.RestirTemporalEnabled);
        ImGui::Checkbox("Spatial Enabled##ReSTIR", &config->RasterConfig.RestirSpatialEnabled);
        config->RasterConfig.RestirClearBuffers |= ImGui::Button("Clear Buffers##ReSTIR");
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    if (config->RasterConfig.FlagEnabledShadowMaps)
    {
        ImGui::SeparatorText("Shadow Map");
        ImGui::Indent(IM_GUI_INDENTATION);
        {
            shadowMatricesDirty |= GuiUtils::FwInputUInt("Cascade Count", &config->RasterConfig.SmCascadeCount);

            shadowMatricesDirty |= GuiUtils::FwInputFloat("Width##SM", &config->RasterConfig.SmWidth);
            shadowMatricesDirty |= GuiUtils::FwInputFloat("Height##SM", &config->RasterConfig.SmHeight);
            shadowMatricesDirty |= GuiUtils::FwInputFloat("Near Plane##SM", &config->RasterConfig.SmNear);
            shadowMatricesDirty |= GuiUtils::FwInputFloat("Far Plane##SM", &config->RasterConfig.SmFar);
            shadowMatricesDirty |= GuiUtils::FwInputFloat("Distance##SM", &config->RasterConfig.SmDirDist);

            GuiUtils::FwInputFloat("Depth Bias Distant##SM", &config->RasterConfig.SmBiasDepthDistant, 0, 0, "%f");
            GuiUtils::FwInputFloat("Normal Bias Distant##SM", &config->RasterConfig.SmBiasNormalDistant, 0, 0, "%f");

            GuiUtils::FwInputFloat("Depth Bias Point##SM", &config->RasterConfig.SmBiasDepthPoint, 0, 0, "%f");
            GuiUtils::FwInputFloat("Normal Bias Point##SM", &config->RasterConfig.SmBiasNormalPoint, 0, 0, "%f");

            GuiUtils::FwInputUInt("PCF Count", &config->RasterConfig.SmPcfCount);
            GuiUtils::FwInputFloat("PCF Radius##SM", &config->RasterConfig.SmPcfRadius);
        }
        ImGui::Unindent(IM_GUI_INDENTATION);
    }

    if (shadowMatricesDirty)
        m_shadowMapManager.MarkMatricesDirty();
}
