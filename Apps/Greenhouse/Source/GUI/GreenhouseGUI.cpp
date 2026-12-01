#include "System/pch.h"
#include "Greenhouse.h"

#include "Scenes.h"
#include "System/Gui.h"
#include "System/GuiUtils.h"
#include "Utils/ConstantsCpp.h"
#include "Utils/D3DUtils.h"
#include "Utils/Helper.h"

void Greenhouse::RenderGUI()
{
    Gui::BeginWindow("Greenhouse", ImVec2(0, 0),
                     ImVec2(Config::GetSystem().WindowAppGuiWidth, Config::GetSystem().RtvHeight));

    if (ImGui::BeginTabBar("Greenhouse"))
    {
        if (ImGui::BeginTabItem("Core"))
        {
            renderGuiCore();
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Scene"))
        {
            renderGuiSceneData();
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Backend"))
        {
            m_currRenderBackend->GUI(&m_config, m_ptFrameDirty);
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    m_ptFrameDirty |= m_sceneDirty | m_renderBackendDirty | m_ptPipelineDirty;

    Gui::EndWindow();
}

void Greenhouse::renderGuiCore()
{
    ImGui::SeparatorText("Scene");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        const char* curName = s_sceneConfigs.at(m_currentSceneIdx).Name.c_str();
        if (GuiUtils::BeginComboWithTooltip("Scene", curName))
        {
            for (size_t i = 0; i < s_sceneConfigs.size(); i++)
            {
                const bool isSelected = m_currentSceneIdx == i;
                if (ImGui::Selectable(s_sceneConfigs.at(i).Name.c_str(), isSelected))
                {
                    m_currentSceneIdx = i;
                    m_sceneDirty = true;
                }

                if (isSelected)
                    ImGui::SetItemDefaultFocus();
            }

            ImGui::EndCombo();
        }

        m_sceneDirty |= ImGui::Button("Reload Scene");
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Render Backend");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        static int e = static_cast<int>(m_config.RenderBackend);
        int c = 0;
        m_renderBackendDirty |= ImGui::RadioButton("Path Tracer", &e, c++);
        m_renderBackendDirty |= ImGui::RadioButton("Forward", &e, c++);
        m_renderBackendDirty |= ImGui::RadioButton("Deferred", &e, c++);
        m_config.RenderBackend = static_cast<RenderBackendMode>(e);

        m_renderBackendSceneDataDirty |= ImGui::Button("Force Reload Render Backend Scene Data");
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Info");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
        ImGui::Text("Frames : %u", m_renderInfo.FrameIndex);
        ImGui::Text("Samples: %u", m_renderInfo.FrameIndex * m_config.PathTracerConfig.SPP);
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Settings##PT");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
#if !NDEBUG
        ImGui::Checkbox("Gizmos Enabled", &m_gizmosEnabled);
#endif
        if (m_sceneManager.GetScene().CPU.IsAnimationInScene)
        {
            m_renderBackendSceneDataDirty |= ImGui::Checkbox("Animation Enabled", &m_config.AnimationEnabled);

            ImGui::Text("Skinning Type:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                static int e = static_cast<int>(m_config.AnimType);
                int c = 0;
                for (auto& name : s_animTypeNames)
                {
                    if (c != 0)
                        ImGui::SameLine();
                    ImGui::RadioButton(name, &e, c++);
                }
                m_config.AnimType = static_cast<AnimationType>(e);
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }
        ImGui::Spacing();

        if (ImGui::Button("Reset Camera to Default"))
        {
            m_cameraController.GetCamera().SetPosition(s_sceneConfigs[m_currentSceneIdx].CameraPosition);
            m_cameraController.GetCamera().SetRotation(s_sceneConfigs[m_currentSceneIdx].CameraPitchYaw);
            m_renderInfo.V = m_cameraController.GetViewMatrix();
            m_renderInfo.InvV = XMMatrixInverse(nullptr, m_renderInfo.V);
            m_ptFrameDirty = true;
        }
        if (ImGui::Button("Reset Camera to Origin"))
        {
            m_cameraController.GetCamera().SetPosition(0,0,0);
            m_cameraController.GetCamera().SetRotation(0,0);
            m_renderInfo.V = m_cameraController.GetViewMatrix();
            m_renderInfo.InvV = XMMatrixInverse(nullptr, m_renderInfo.V);
            m_ptFrameDirty = true;
        }
        ImGui::Spacing();

        m_ptFrameDirty |= ImGui::Checkbox("True Random Seed", &m_config.PathTracerConfig.TrueRandomSeedMode);
        m_ptFrameDirty |= GuiUtils::FwInputUInt("Seed", &m_config.PathTracerConfig.Seed);
        m_ptFrameDirty |= GuiUtils::FwInputUInt("SPP", &m_config.PathTracerConfig.SPP);
        m_ptFrameDirty |= GuiUtils::FwInputUInt("Max Ray Depth", &m_config.PathTracerConfig.MaxRayDepth);
        m_ptFrameDirty |= GuiUtils::FwInputUInt("Max Shadow Depth", &m_config.PathTracerConfig.MaxShadowRayDepth);
        m_ptFrameDirty |= GuiUtils::FwInputUInt("Max Frames", &m_config.PathTracerConfig.MaxFrameCount);
        m_ptFrameDirty |= GuiUtils::FwInputUInt("RR Min Bounces", &m_config.PathTracerConfig.RussianRouletteMinBounces);
        m_ptFrameDirty |= GuiUtils::FwInputFloat("Firefly Threshold", &m_config.PathTracerConfig.FireFlyThreshold);
        ImGui::Spacing();

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));

        // BxDF Mode
        {
            ImGui::Text("BxDF:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                static int e = static_cast<int>(m_config.PathTracerConfig.BxdfMode);
                int c = 0;
                for (auto& name : s_bxdfNames)
                {
                    if (c != 0)
                        ImGui::SameLine();
                    m_ptPipelineDirty |= ImGui::RadioButton(name, &e, c++);
                }
                m_config.PathTracerConfig.BxdfMode = static_cast<BxdfMode>(e);
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }

        // MM Type
        {
            ImGui::Text("Microfacet Model:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                static int e = static_cast<int>(m_config.PathTracerConfig.MicrofacetModelType);
                int c = 0;
                for (auto & mmName : s_mmNames)
                {
                    if (c % 2 == 1)
                        ImGui::SameLine();
                    m_ptPipelineDirty |= ImGui::RadioButton(mmName, &e, c++);
                }
                m_config.PathTracerConfig.MicrofacetModelType = static_cast<MicrofacetModelType>(e);
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }

#if CHERRY_DEBUG_FEATURES_ENABLED
        const bool prevQuickSwitchEnabled = m_config.PathTracerConfig.DebugInfo.FeatFlagQuickSwitchEnabled;
        m_ptPipelineDirty |= ImGui::Checkbox("Feature Flag Quick Switch Mode", &m_config.PathTracerConfig.DebugInfo.FeatFlagQuickSwitchEnabled);
        ImGui::Spacing();
        const bool quickSwitchEnabled = m_config.PathTracerConfig.DebugInfo.FeatFlagQuickSwitchEnabled;

        // Runtime = Comptime; Comptime = TRUE
        if (!prevQuickSwitchEnabled && quickSwitchEnabled)
        {
            for (int i = 0; i < FEAT_FLAG_COUNT_CORE; i++)
            {
                const auto flag = static_cast<FeatFlagsCORE>(1 << i);
                if (s_featFlagsIsQsCORE[i])
                {
                    const auto comptimeFlagEnabled = GetFeatFlag(m_config.PathTracerConfig.FlagsCore, flag);
                    SetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsCoreQS, flag, comptimeFlagEnabled);
                    SetFeatFlag(m_config.PathTracerConfig.FlagsCore, flag, true);
                }
            }

            for (int i = 0; i < FEAT_FLAG_COUNT_ADV; i++)
            {
                const auto flag = static_cast<FeatFlagsADV>(1 << i);
                if (s_featFlagsIsQsADV[i])
                {
                    const auto comptimeFlagEnabled = GetFeatFlag(m_config.PathTracerConfig.FlagsAdv, flag);
                    SetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsAdvQS, flag, comptimeFlagEnabled);
                    SetFeatFlag(m_config.PathTracerConfig.FlagsAdv, flag, true);
                }
            }

            for (int i = 0; i < FEAT_FLAG_COUNT_DBG; i++)
            {
                const auto flag = static_cast<FeatFlagsDBG>(1 << i);
                if (s_featFlagsIsQsDBG[i])
                {
                    const auto comptimeFlagEnabled = GetFeatFlag(m_config.PathTracerConfig.DebugInfo.FlagsDebug, flag);
                    SetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsDebugQS, flag, comptimeFlagEnabled);
                    SetFeatFlag(m_config.PathTracerConfig.DebugInfo.FlagsDebug, flag, true);
                }
            }
        }

        // Comptime = Runtime
        if (prevQuickSwitchEnabled && !quickSwitchEnabled)
        {
            for (int i = 0; i < FEAT_FLAG_COUNT_CORE; i++)
            {
                const auto flag = static_cast<FeatFlagsCORE>(1 << i);
                if (s_featFlagsIsQsCORE[i])
                {
                    const auto runtimeFlagEnabled = GetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsCoreQS, flag);
                    SetFeatFlag(m_config.PathTracerConfig.FlagsCore, flag, runtimeFlagEnabled);
                }
            }

            for (int i = 0; i < FEAT_FLAG_COUNT_ADV; i++)
            {
                const auto flag = static_cast<FeatFlagsADV>(1 << i);
                if (s_featFlagsIsQsADV[i])
                {
                    const auto runtimeFlagEnabled = GetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsAdvQS, flag);
                    SetFeatFlag(m_config.PathTracerConfig.FlagsAdv, flag, runtimeFlagEnabled);
                }
            }

            for (int i = 0; i < FEAT_FLAG_COUNT_DBG; i++)
            {
                const auto flag = static_cast<FeatFlagsDBG>(1 << i);
                if (s_featFlagsIsQsDBG[i])
                {
                    const auto runtimeFlagEnabled = GetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsDebugQS, flag);
                    SetFeatFlag(m_config.PathTracerConfig.DebugInfo.FlagsDebug, flag, runtimeFlagEnabled);
                }
            }
        }
#else
        constexpr bool quickSwitchEnabled = false;
#endif

        constexpr FeatFlagsCORE lsdDirtyFlagsCore = static_cast<FeatFlagsCORE>(eCORE_EnvironmentMap | eCORE_Emission | eCORE_Punctuals | eCORE_AliasTables);
        constexpr FeatFlagsADV lsdDirtyFlagsAdv = static_cast<FeatFlagsADV>(0);

        const uint32_t numFlagColumns = quickSwitchEnabled ? 4 : 2;

        ImGui::Text("Feature Flags Core:");
        ImGui::Indent(IM_GUI_INDENTATION);
        if (ImGui::BeginTable("Feature Flags Core", numFlagColumns))
        {
            if (quickSwitchEnabled)
            {
                ImGui::TableSetupColumn("QS", ImGuiTableColumnFlags_WidthFixed, 12.0f);
                ImGui::TableSetupColumn("Comptime", ImGuiTableColumnFlags_None);
                ImGui::TableSetupColumn("QS", ImGuiTableColumnFlags_WidthFixed, 12.0f);
                ImGui::TableSetupColumn("Comptime", ImGuiTableColumnFlags_None);
                ImGui::TableHeadersRow();
            }

            for (int i = 0; i < FEAT_FLAG_COUNT_CORE; i++)
            {
                ImGui::TableNextColumn();

                const auto flag = static_cast<FeatFlagsCORE>(1 << i);

#if CHERRY_DEBUG_FEATURES_ENABLED
                if (quickSwitchEnabled)
                {
                    if (s_featFlagsIsQsCORE[i])
                    {
                        bool isEnabled = GetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsCoreQS, flag);
                        const bool changed = ImGui::Checkbox((std::string("##") + s_featFlagNamesCORE[i]).c_str(), &isEnabled);
                        SetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsCoreQS, flag, isEnabled);
                        ImGui::SetItemTooltip("%s", s_featFlagNamesCORE[i]);

                        if (changed)
                            CherryPrint("(QS) Toggled " << s_featFlagNamesCORE[i] << " to " << std::to_string(isEnabled));

                        m_ptFrameDirty |= changed;
                        m_lsdDirty |= changed && (flag & lsdDirtyFlagsCore) != 0;
                    }
                    ImGui::TableNextColumn();
                }
#endif

                bool isEnabled = GetFeatFlag(m_config.PathTracerConfig.FlagsCore, flag);
                const bool changed = ImGui::Checkbox(s_featFlagNamesCORE[i], &isEnabled);
                SetFeatFlag(m_config.PathTracerConfig.FlagsCore, flag, isEnabled);

                if (changed)
                    CherryPrint("Toggled " << s_featFlagNamesCORE[i] << " to " << std::to_string(isEnabled));

                m_ptPipelineDirty |= changed;
                m_lsdDirty |= changed && (flag & lsdDirtyFlagsCore) != 0;

                ImGui::SetItemTooltip("%s", s_featFlagNamesCORE[i]);
            }

            ImGui::EndTable();
        }
        ImGui::Unindent(IM_GUI_INDENTATION);
        ImGui::Spacing();

        ImGui::Text("Feature Flags Advanced:");
        ImGui::Indent(IM_GUI_INDENTATION);
        if (ImGui::BeginTable("Feature Flags Advanced", numFlagColumns))
        {
            if (quickSwitchEnabled)
            {
                ImGui::TableSetupColumn("QS", ImGuiTableColumnFlags_WidthFixed, 12.0f);
                ImGui::TableSetupColumn("Comptime", ImGuiTableColumnFlags_None);
                ImGui::TableSetupColumn("QS", ImGuiTableColumnFlags_WidthFixed, 12.0f);
                ImGui::TableSetupColumn("Comptime", ImGuiTableColumnFlags_None);
                ImGui::TableHeadersRow();
            }

            for (int i = 0; i < FEAT_FLAG_COUNT_ADV; i++)
            {
                ImGui::TableNextColumn();

                const auto flag = static_cast<FeatFlagsADV>(1 << i);

#if CHERRY_DEBUG_FEATURES_ENABLED
                if (quickSwitchEnabled)
                {
                    if (s_featFlagsIsQsADV[i])
                    {
                        bool isEnabled = GetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsAdvQS, flag);
                        const bool changed = ImGui::Checkbox((std::string("##") + s_featFlagNamesADV[i]).c_str(), &isEnabled);
                        SetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsAdvQS, flag, isEnabled);
                        ImGui::SetItemTooltip("%s", s_featFlagNamesADV[i]);

                        if (changed)
                            CherryPrint("(QS) Toggled " << s_featFlagNamesADV[i] << " to " << std::to_string(isEnabled));

                        m_ptFrameDirty |= changed;
                        m_lsdDirty |= changed && (flag & lsdDirtyFlagsAdv) != 0;
                    }
                    ImGui::TableNextColumn();
                }
#endif

                bool isEnabled = GetFeatFlag(m_config.PathTracerConfig.FlagsAdv, flag);
                const bool changed = ImGui::Checkbox(s_featFlagNamesADV[i], &isEnabled);
                SetFeatFlag(m_config.PathTracerConfig.FlagsAdv, flag, isEnabled);

                if (changed)
                    CherryPrint("Toggled " << s_featFlagNamesADV[i] << " to " << std::to_string(isEnabled));

                m_ptPipelineDirty |= changed;
                m_lsdDirty |= changed && (flag & lsdDirtyFlagsAdv) != 0;

                ImGui::SetItemTooltip("%s", s_featFlagNamesADV[i]);
            }

            ImGui::EndTable();
        }
        ImGui::Unindent(IM_GUI_INDENTATION);
        ImGui::Spacing();

        ImGui::PopStyleVar();

        if (m_config.RenderBackend == RenderBackendMode::eForward || m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_DirectionalLight))
        {
            bool dirLightDirty = false;
            ImGui::Text("Directional Light:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                dirLightDirty |= GuiUtils::FwInputFloat3("Dir Light Dir", (float*)&m_config.RenderBackendConfig.DirLightDirection);
                dirLightDirty |= GuiUtils::FwColorEdit3("Dir Light Color", (float*)&m_config.RenderBackendConfig.DirLightColor);
                dirLightDirty |= GuiUtils::FwInputFloat("Dir Light Intensity", &m_config.RenderBackendConfig.DirLightIntensity);
                dirLightDirty |= GuiUtils::FwInputFloat("Dir Light Radius", &m_config.RenderBackendConfig.DirLightCosAngularRadius);
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();

            m_ptFrameDirty |= dirLightDirty;
            if (dirLightDirty && m_config.RenderBackend == RenderBackendMode::eForward)
                m_forward.MarkShadowMapMatricesDirty();
        }

        if (m_config.RenderBackend == RenderBackendMode::eForward || m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_EnvironmentMap))
        {
            ImGui::Text("Environment Map:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                const std::string selectedEnvMap = wstringToString(m_environmentMapFiles.at(m_currentEnvMapIdx));

                if (GuiUtils::BeginComboWithTooltip("Environment Map##Combo", selectedEnvMap.c_str()))
                {
                    for (size_t i = 0; i < m_environmentMapFiles.size(); i++)
                    {
                        const bool isSelected = m_currentEnvMapIdx == i;
                        const std::string envMap = wstringToString(m_environmentMapFiles.at(i));
                        if (ImGui::Selectable(envMap.c_str(), isSelected))
                        {
                            m_currentEnvMapIdx = i;
                            m_envMapDirty = true;
                        }

                        if (isSelected)
                            ImGui::SetItemDefaultFocus();
                    }

                    ImGui::EndCombo();
                }

                m_envMapDirty |= GuiUtils::FwInputFloat("Rotation##Env", &m_envMapRotation);
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }

        if (m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_NEE))
        {
            ImGui::Text("Direct Light Sampling:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                m_ptFrameDirty |= GuiUtils::FwInputUInt("Num Samples##DirectLighting", &m_config.PathTracerConfig.DirectNumSamples);
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }

        {
            ImGui::Text("Post Processing:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                GuiUtils::FwInputFloat("White Point", &m_config.RenderBackendConfig.PostProcessWhitePoint);
                GuiUtils::FwInputFloat("Exposure##PP", &m_config.RenderBackendConfig.PostProcessExposure);
                GuiUtils::FwInputFloat("Bloom Blend Fraction##PP", &m_config.RenderBackendConfig.PostProcessBloomBlendFraction);
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }

        const bool restirDiEnabled = m_config.PathTracerConfig.FeatFlagEnabledAdv(eADV_RestirDI);
        const bool restirGiEnabled = m_config.PathTracerConfig.FeatFlagEnabledAdv(eADV_RestirGI);
        const bool restirPtEnabled = m_config.PathTracerConfig.FeatFlagEnabledAdv(eADV_RestirPT);
        if (restirDiEnabled || restirGiEnabled || restirPtEnabled)
        {
            ImGui::Text("ReSTIR:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                m_ptFrameDirty |= ImGui::Checkbox("Temporal", &m_config.PathTracerConfig.RestirTemporalEnabled);
                m_ptFrameDirty |= ImGui::Checkbox("Spatial", &m_config.PathTracerConfig.RestirSpatialEnabled);
                m_ptFrameDirty |= GuiUtils::FwInputUInt("Num Candidates", &m_config.PathTracerConfig.RestirGenCandidatesCount);
                m_ptFrameDirty |= GuiUtils::FwInputUInt("Num Spatial Samples", &m_config.PathTracerConfig.RestirSpatialNumSamples);
                m_ptFrameDirty |= GuiUtils::FwInputUInt("Confidence Cap (Temporal, DI)", &m_config.PathTracerConfig.RestirTemporalConfidenceCapDI);
                m_ptFrameDirty |= GuiUtils::FwInputUInt("Confidence Cap (Temporal, GI)", &m_config.PathTracerConfig.RestirTemporalConfidenceCapGI);
                m_ptFrameDirty |= GuiUtils::FwInputUInt("Confidence Cap (Temporal, PT)", &m_config.PathTracerConfig.RestirTemporalConfidenceCapPT);
                m_ptFrameDirty |= GuiUtils::FwInputUInt("Confidence Cap (Spatial, DI)", &m_config.PathTracerConfig.RestirSpatialConfidenceCapDI);
                m_ptFrameDirty |= GuiUtils::FwInputUInt("Confidence Cap (Spatial, GI)", &m_config.PathTracerConfig.RestirSpatialConfidenceCapGI);
                m_ptFrameDirty |= GuiUtils::FwInputUInt("Confidence Cap (Spatial, PT)", &m_config.PathTracerConfig.RestirSpatialConfidenceCapPT);
                m_ptFrameDirty |= GuiUtils::FwInputFloat("Normal Div Threshold (Temporal)", &m_config.PathTracerConfig.RestirTemporalNormalDivThreshold);
                m_ptFrameDirty |= GuiUtils::FwInputFloat("Depth Div Threshold (Temporal)", &m_config.PathTracerConfig.RestirTemporalDepthDivThreshold);
                m_ptFrameDirty |= GuiUtils::FwInputFloat("Normal Div Threshold (Spatial)", &m_config.PathTracerConfig.RestirSpatialNormalDivThreshold);
                m_ptFrameDirty |= GuiUtils::FwInputFloat("Depth Div Threshold (Spatial)", &m_config.PathTracerConfig.RestirSpatialDepthDivThreshold);
                m_ptFrameDirty |= GuiUtils::FwInputFloat("Spatial Radius", &m_config.PathTracerConfig.RestirSpatialRadius);

                if (ImGui::Button("Clear Reservoir Buffer"))
                {
                    m_pathTracer.ScheduleRestirClear();
                    m_ptFrameDirty = true;
                }
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }

        if (m_config.PathTracerConfig.FeatFlagEnabledAdv(eADV_GradientDomain))
        {
            ImGui::Text("Gradient Domain PT:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                ImGui::Checkbox("SPR Enabled", &m_config.PathTracerConfig.PoissonReconstructionEnabled);
                GuiUtils::FwInputUInt("SPR Iterations", &m_config.PathTracerConfig.SprNumIterations);
                GuiUtils::FwInputFloat("SPR Alpha", &m_config.PathTracerConfig.SprAlpha);
                ImGui::Spacing();

                ImGui::Checkbox("SS-Gradients", &m_config.PathTracerConfig.ScreenSpaceGradients);
                ImGui::Checkbox("Display Gradient X", &m_config.PathTracerConfig.DisplayGradientX);
                ImGui::Checkbox("Display Gradient Y", &m_config.PathTracerConfig.DisplayGradientY);
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }

        if (m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_DepthOfField))
        {
            ImGui::Text("Depth of Field:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                m_ptFrameDirty |= GuiUtils::FwDragFloat("Focal Distance", &m_config.PathTracerConfig.DofFocalDist, 0.05f);
                m_ptFrameDirty |= GuiUtils::FwInputFloat("Lens Radius", &m_config.PathTracerConfig.DofLensRadius);
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }

        if (m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_Transient))
        {
            ImGui::Text("Transient Rendering:");
            ImGui::Indent(IM_GUI_INDENTATION);
            {
                m_ptFrameDirty |= GuiUtils::FwInputInt("Light Index", &m_config.PathTracerConfig.TransientLightIndex);
                m_ptFrameDirty |= GuiUtils::FwDragFloat("Time Since Start", &m_config.PathTracerConfig.TransientTimeSinceStart, 0.1f);
                m_ptFrameDirty |= GuiUtils::FwInputFloat("Pulse Duration", &m_config.PathTracerConfig.TransientPulseDuration);
                m_ptFrameDirty |= GuiUtils::FwInputFloat("Speed of Light", &m_config.PathTracerConfig.TransientSpeedOfLight);

#if !NDEBUG // TODO: Snapshots shouldn't require debug mode anymore
                GuiUtils::FwInputUInt("Transient Video - Num Frames", &m_config.PathTracerConfig.TransientRenderNumFrames);
                GuiUtils::FwInputUInt("Transient Video - Num Samples", &m_config.PathTracerConfig.TransientRenderNumSamples);
                GuiUtils::FwInputFloat("Transient Video - Total Time", &m_config.PathTracerConfig.TransientRenderTotalTime);
                if (m_scheduledTransientRenderFrameIdx == -1)
                {
                    if (ImGui::Button("Generate Transient Video"))
                    {
                        m_scheduledTransientRenderFrameIdx = 0;
                        m_scheduledTransientRenderSampleIdx = 0;
                        m_ptFrameDirty = true;
                    }
                }
                else
                {
                    const float framePercent = m_scheduledTransientRenderFrameIdx / static_cast<float>(m_config.PathTracerConfig.TransientRenderNumFrames);
                    const float samplePercent = m_scheduledTransientRenderSampleIdx / static_cast<float>(m_config.PathTracerConfig.TransientRenderNumSamples);
                    ImGui::Text("Transient Rendering in Progress:\nFrames: %.2f%%\nSamples: %.2f%%", framePercent*100.0f, samplePercent*100.0f);
                }
#endif
            }
            ImGui::Unindent(IM_GUI_INDENTATION);
            ImGui::Spacing();
        }

        if (m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_NEE))
        {
            if (ImGui::CollapsingHeader("LSD"))
            {
                ImGui::Indent(IM_GUI_INDENTATION);
                ImGui::Text("Env Map Weight: %f", m_lightImportanceSampler.GetEnvMapWeight());
                ImGui::Text("Punctual Weight  : %f", m_lightImportanceSampler.GetPunctualWeight());
                ImGui::Text("EmissiveWeight  : %f", m_lightImportanceSampler.GetEmissiveWeight());

                m_lsdDirty |= ImGui::Button("Reload Light LSDs");

                const bool aliasTablesEnabled = m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_AliasTables);
                const int numColumns = aliasTablesEnabled ? 5 : 4;

                if (ImGui::BeginTable("LSD Table", numColumns))
                {
                    ImGui::TableSetupColumn("Idx");
                    ImGui::TableSetupColumn("Type");

                    if (aliasTablesEnabled)
                    {
                        ImGui::TableSetupColumn("PDF");
                        ImGui::TableSetupColumn("Threshold");
                        ImGui::TableSetupColumn("Alias");
                    }
                    else
                    {
                        ImGui::TableSetupColumn("PDF");
                        ImGui::TableSetupColumn("CDF");
                    }

                    ImGui::TableHeadersRow();

                    const auto& cpuLightCdf = m_lightImportanceSampler.GetCpuLightsCdf();
                    const auto& cpuLightAlias = m_lightImportanceSampler.GetCpuLightsAlias();
                    for (int i = 0; i < m_lightImportanceSampler.GetLsdCount(); ++i)
                    {
                        ImGui::TableNextRow();

                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("%i", i);

                        ImGui::TableSetColumnIndex(1);
                        if (i < m_lightImportanceSampler.GetLsdBasePunctuals())
                            ImGui::TextUnformatted("EnvMap");
                        else if (i < m_lightImportanceSampler.GetLsdBaseEmissives())
                        {
                            uint32_t puncIdx = i - m_lightImportanceSampler.GetLsdBasePunctuals();
                            if (m_sceneManager.GetCPU().MegaBufferPunctualLights[puncIdx].Type == PunctualLightType::ePoint)
                                ImGui::TextUnformatted("Point");
                            else if (m_sceneManager.GetCPU().MegaBufferPunctualLights[puncIdx].Type == PunctualLightType::eDistant)
                                ImGui::TextUnformatted("Distant");
                            else if (m_sceneManager.GetCPU().MegaBufferPunctualLights[puncIdx].Type == PunctualLightType::eSpot)
                                ImGui::TextUnformatted("Spot");
                            else if (m_sceneManager.GetCPU().MegaBufferPunctualLights[puncIdx].Type == PunctualLightType::eRect)
                                ImGui::TextUnformatted("Rect");
                            else
                                ImGui::TextUnformatted("Unknown");
                        }
                        else
                            ImGui::TextUnformatted("Emissive");

                        if (aliasTablesEnabled)
                        {
                            if (cpuLightAlias.size() > 0)
                            {
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Text("%.9f", cpuLightAlias[i].PDF);

                                ImGui::TableSetColumnIndex(3);
                                ImGui::Text("%.9f", cpuLightAlias[i].Threshold);

                                ImGui::TableSetColumnIndex(4);
                                if (cpuLightAlias[i].Alias == i)
                                    ImGui::TextUnformatted("-");
                                else
                                    ImGui::Text("%i", cpuLightAlias[i].Alias);
                            }
                        }
                        else
                        {
                            if (cpuLightCdf.size() > 0)
                            {
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Text("%.9f", cpuLightCdf[i].PDF);

                                ImGui::TableSetColumnIndex(3);
                                ImGui::Text("%.9f", cpuLightCdf[i].CDF);
                            }
                        }
                    }
                }
                ImGui::EndTable();
                ImGui::Unindent(IM_GUI_INDENTATION);
            }
            ImGui::Spacing();
        }

#if CHERRY_DEBUG_FEATURES_ENABLED
        if (ImGui::CollapsingHeader("Feature Flags Debug"))
        {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));

            ImGui::Indent(IM_GUI_INDENTATION);
            if (ImGui::BeginTable("Feature Flags Debug", numFlagColumns))
            {
                if (quickSwitchEnabled)
                {
                    ImGui::TableSetupColumn("QS", ImGuiTableColumnFlags_WidthFixed, 12.0f);
                    ImGui::TableSetupColumn("Comptime", ImGuiTableColumnFlags_None);
                    ImGui::TableSetupColumn("QS", ImGuiTableColumnFlags_WidthFixed, 12.0f);
                    ImGui::TableSetupColumn("Comptime", ImGuiTableColumnFlags_None);
                    ImGui::TableHeadersRow();
                }

                for (int i = 0; i < FEAT_FLAG_COUNT_DBG; i++)
                {
                    ImGui::TableNextColumn();

                    const auto flag = static_cast<FeatFlagsDBG>(1 << i);

                    if (quickSwitchEnabled)
                    {
                        if (s_featFlagsIsQsDBG[i])
                        {
                            bool isEnabled = GetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsDebugQS, flag);
                            m_ptFrameDirty |= ImGui::Checkbox((std::string("##") + s_featFlagNamesDBG[i]).c_str(), &isEnabled);
                            SetFeatFlag(m_config.PathTracerConfig.DebugInfo.FeatFlagsDebugQS, flag, isEnabled);
                            ImGui::SetItemTooltip("%s", s_featFlagNamesDBG[i]);
                        }
                        ImGui::TableNextColumn();
                    }

                    bool isEnabled = GetFeatFlag(m_config.PathTracerConfig.DebugInfo.FlagsDebug, flag);
                    m_ptPipelineDirty |= ImGui::Checkbox(s_featFlagNamesDBG[i], &isEnabled);
                    SetFeatFlag(m_config.PathTracerConfig.DebugInfo.FlagsDebug, flag, isEnabled);
                    ImGui::IsItemDeactivatedAfterEdit();

                    ImGui::SetItemTooltip("%s", s_featFlagNamesDBG[i]);
                }
                ImGui::EndTable();

                if (ImGui::Button("Clear all##Debug Flags"))
                {
                    m_ptPipelineDirty |= (m_config.PathTracerConfig.DebugInfo.FlagsDebug != 0);
                    m_config.PathTracerConfig.DebugInfo.FlagsDebug = static_cast<FeatFlagsDBG>(0);
                }
            }

            ImGui::PopStyleVar();
            ImGui::Unindent(IM_GUI_INDENTATION);
        }
        ImGui::Spacing();

        if (!m_config.PathTracerConfig.FeatFlagEnabledDebug(eDBG_OutputColor))
        {
            m_config.PathTracerConfig.DebugInfo.OutputColorIdx = DebugOutputIndex::eDebugOutput_Disabled;
            m_config.PathTracerConfig.DebugInfo.OutputColorRemap = DebugOutputColorRemap::eNone;
        }

        if (m_config.PathTracerConfig.FeatFlagEnabledDebug(eDBG_Scales))
        {
            if (ImGui::CollapsingHeader("Scales"))
            {
                ImGui::Indent(IM_GUI_INDENTATION);

                static bool dragFloatMode = true;
                ImGui::Checkbox("Drag Float Mode", &dragFloatMode);

                auto scaleFunc = [&](const char* label, float* v)
                {
                    if (ImGui::Button((std::string(" 0/1 ##") + label).c_str()))
                    {
                        *v = *v == 0.0f ? 1.0f : 0.0f;
                        m_ptFrameDirty = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button((std::string(" I ##") + label).c_str()))
                    {
                        *v = *v * 1.1f;
                        m_ptFrameDirty = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button((std::string(" D ##") + label).c_str()))
                    {
                        *v = *v * 0.9f;
                        m_ptFrameDirty = true;
                    }
                    ImGui::SameLine();

                    if (dragFloatMode)
                        m_ptFrameDirty |= GuiUtils::FwDragFloat(label, v, 0.05f, 0.0f, 0.0f);
                    else
                        m_ptFrameDirty |= GuiUtils::FwInputFloat(label, v);
                };
                scaleFunc("Global##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensityGlobal);
                scaleFunc("Direct##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensityDirect);
                scaleFunc("Indirect##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensityIndirect);
                scaleFunc("Env Map##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensityEnvMap);
                scaleFunc("Punctuals##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensityPunctual);
                scaleFunc("Emission##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensityEmission);
                scaleFunc("Point##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensityPoint);
                scaleFunc("Distant##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensityDistant);
                scaleFunc("Spot##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensitySpot);
                scaleFunc("Rect##scales", &m_config.PathTracerConfig.DebugInfo.ScaleIntensityRect);
                scaleFunc("Point Radius##scales", &m_config.PathTracerConfig.DebugInfo.ScalePointLightRadius);
                scaleFunc("F##scales", &m_config.PathTracerConfig.DebugInfo.ScaleF);
                scaleFunc("D##scales", &m_config.PathTracerConfig.DebugInfo.ScaleD);
                scaleFunc("G##scales", &m_config.PathTracerConfig.DebugInfo.ScaleG);
                scaleFunc("Diffuse##scales", &m_config.PathTracerConfig.DebugInfo.ScaleDiffuse);
                scaleFunc("Specular##scales", &m_config.PathTracerConfig.DebugInfo.ScaleSpecular);
                scaleFunc("Reflect##scales", &m_config.PathTracerConfig.DebugInfo.ScaleReflect);
                scaleFunc("Refract##scales", &m_config.PathTracerConfig.DebugInfo.ScaleRefract);

                ImGui::Unindent(IM_GUI_INDENTATION);
            }
            ImGui::Spacing();
        }

        if (m_config.PathTracerConfig.FeatFlagEnabledDebug(eDBG_ForceLightIndex))
        {
            m_ptFrameDirty |= GuiUtils::FwInputInt("Forced Light Index", &m_config.PathTracerConfig.DebugInfo.ForcedLightIndex);
            ImGui::Spacing();
        }

        if (m_config.PathTracerConfig.FeatFlagEnabledDebug(eDBG_FixedMisNeeManual))
        {
            m_ptFrameDirty |= GuiUtils::FwDragFloat("Fixed MIS NEE", &m_config.PathTracerConfig.DebugInfo.FixedMisNee, 0.05f, 0.0f, 1.0f);
            ImGui::Text("NEE=%.3f, BXDF=%.3f", m_config.PathTracerConfig.DebugInfo.FixedMisNee, 1 - m_config.PathTracerConfig.DebugInfo.FixedMisNee);
            ImGui::Spacing();
        }
#endif
    }
    ImGui::Unindent(IM_GUI_INDENTATION);

    ImGui::SeparatorText("Tools:");
    ImGui::Indent(IM_GUI_INDENTATION);
    {
#if !NDEBUG
        ImGui::Checkbox("Snapshot is LDR", &m_isSnapshotPtLDR);

        static char buff[256];
        ImGui::InputText("Snapshot Path", buff, 256);

        if (ImGui::Button("Take Snapshot (PT)"))
        {
            if (buff[0] == '\0')
                m_scheduledSnapshotPT = std::string(BUILD_DIR) + "/Snapshots/Default_PT";
            else
                m_scheduledSnapshotPT = std::string(BUILD_DIR) + "/Snapshots/" + buff;
        }
#endif

        if (ImGui::Button("Print Camera Location"))
        {
            const float posX = m_cameraController.GetCamera().GetPosition().x;
            const float posY = m_cameraController.GetCamera().GetPosition().y;
            const float posZ = m_cameraController.GetCamera().GetPosition().z;
            CherryPrint(".CameraPosition = {" << std::to_string(posX) << ", " << std::to_string(posY) << ", " << std::to_string(posZ) << "},");
            const float pitch = m_cameraController.GetCamera().GetPitch();
            const float yaw = m_cameraController.GetCamera().GetYaw();
            CherryPrint(".CameraPitchYaw = {" << std::to_string(pitch) << ", " << std::to_string(yaw) << "},");
        }
    }
    ImGui::Unindent(IM_GUI_INDENTATION);
}

void renderGuiSceneDataMaterial(SceneCPU* sceneCpu, const uint32_t materialIdx)
{
    CherryAssert(materialIdx < sceneCpu->MegaBufferMaterialsCount);
    auto& mat = sceneCpu->MegaBufferMaterials[materialIdx];

    GuiUtils::FwColorEdit4((std::string("Albedo##") + std::to_string(materialIdx)).c_str(), reinterpret_cast<float*>(&mat.Albedo));
    GuiUtils::FwColorEdit3((std::string("Emissive Color##") + std::to_string(materialIdx)).c_str(), reinterpret_cast<float*>(&mat.EmissiveColor));
    GuiUtils::FwColorEdit3((std::string("Transmission Color##") + std::to_string(materialIdx)).c_str(), reinterpret_cast<float*>(&mat.TransmissionColor));

    GuiUtils::FwInputFloat((std::string("Emissive Strength##") + std::to_string(materialIdx)).c_str(), &mat.EmissiveStrength);
    GuiUtils::FwInputFloat((std::string("Transmission Factor##") + std::to_string(materialIdx)).c_str(), &mat.TransmissionFactor);

    GuiUtils::FwInputFloat((std::string("Roughness##") + std::to_string(materialIdx)).c_str(), &mat.Roughness);
    GuiUtils::FwInputFloat((std::string("Metallic##") + std::to_string(materialIdx)).c_str(), &mat.Metallic);
    GuiUtils::FwInputFloat((std::string("SpecularFactor##") + std::to_string(materialIdx)).c_str(), &mat.SpecularFactor);
    GuiUtils::FwInputFloat((std::string("Aniso Strength##") + std::to_string(materialIdx)).c_str(), &mat.AnisoStrength);
    GuiUtils::FwInputFloat((std::string("IOR N##") + std::to_string(materialIdx)).c_str(), &mat.IOR_N);

    auto textureText = [&](const int texIdx, const char* name)
    {
        if (texIdx == -1)
            ImGui::Text("%s Texture: None", name);
        else
            ImGui::Text("%s Texture: %s", name, sceneCpu->TextureFilepaths[texIdx]);
    };

    textureText(mat.TexIdxAlbedo, "Albedo");
    textureText(mat.TexIdxNormal, "Normal");
    textureText(mat.TexIdxRoughness, "Roughness");
    textureText(mat.TexIdxMetallic, "Metallic");
    textureText(mat.TexIdxEmissive, "Emissive");
    textureText(mat.TexIdxAnisotropy, "Anisotropy");
    textureText(mat.TexIdxClearcoat, "Clearcoat");
    textureText(mat.TexIdxClearcoatRoughness, "Clearcoat R");
    textureText(mat.TexIdxClearcoatNormal, "Clearcoat N");
    textureText(mat.TexIdxSheenColor, "Sheen");
    textureText(mat.TexIdxSheenRoughness, "Sheen R");
    textureText(mat.TexIdxTransmissionFactor, "Transmission");
}

void Greenhouse::renderGuiSceneData()
{
    ImGui::Text("%s Scene Data", s_sceneConfigs.at(m_currentSceneIdx).Name.c_str());
    ImGui::Spacing();

    auto& sceneCPU = m_sceneManager.GetCPU();

    const std::string labelObjects = std::string("Objects (") + std::to_string(sceneCPU.ObjectCount) + ")";
    if (ImGui::CollapsingHeader(labelObjects.c_str()))
    {
        ImGui::Indent(IM_GUI_INDENTATION/4);

        for (int i = 0; i < sceneCPU.ObjectCount; i++)
        {
            std::string labelObjI = std::string("(") + std::to_string(i) + ")";
#if _DEBUG
            // TODO: Broken on LightTest
            //if (sceneCPU.Objects[i].DebugName)
            //    labelObjI += std::string(" ") + sceneCPU.Objects[i].DebugName;
#endif
            if (ImGui::TreeNode(labelObjI.c_str()))
            {
                ImGui::Indent(IM_GUI_INDENTATION/4);
                ImGui::Text("Material Index: %i", sceneCPU.Objects[i].MaterialIndex);
                ImGui::Text("Index Count: %i", sceneCPU.Objects[i].IndexCount);
                ImGui::Text("Vertex Count: %i", sceneCPU.Objects[i].VertexCount);
                ImGui::Text("Index Offset: %i", sceneCPU.Objects[i].MegaBufferIndexOffset);
                ImGui::Text("Vertex Offset: %i", sceneCPU.Objects[i].MegaBufferVertexOffset);

                if (ImGui::TreeNode((std::string("View Material##") + labelObjI).c_str()))
                {
                    ImGui::Indent(IM_GUI_INDENTATION/4);
                    renderGuiSceneDataMaterial(&sceneCPU, sceneCPU.Objects[i].MaterialIndex);
                    ImGui::Unindent(IM_GUI_INDENTATION/4);
                    ImGui::TreePop();
                }

                ImGui::Unindent(IM_GUI_INDENTATION/4);
                ImGui::TreePop();
            }
        }

        ImGui::Unindent(IM_GUI_INDENTATION/4);
    }
}