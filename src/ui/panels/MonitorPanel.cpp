#include "Panels.h"
#include "../../App.h"
#include "../../framegen/FramePacing.h"
#include <imgui.h>
#include <vector>
#include <deque>
#include <string>
#include <cstdio>
#include <algorithm>
#include <commdlg.h>
#include <filesystem>
#include <ctime>

namespace lsalt {

namespace {
std::wstring PickCsvSavePath() {
    wchar_t fileBuf[MAX_PATH] = L"lsalt_session_history.csv";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = L"CSV Files (*.csv)\0*.csv\0All Files\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"csv";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"Export Performance Session History";
    if (GetSaveFileNameW(&ofn)) return fileBuf;
    return {};
}

std::string FormatSessionDate(int64_t unixSeconds) {
    const std::time_t t = static_cast<std::time_t>(unixSeconds);
    std::tm local{};
    if (localtime_s(&local, &t) != 0) return "Unknown";
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &local);
    return buf;
}

void PlotHistory(const char* label, const std::deque<float>& history, const char* overlay) {
    if (history.empty()) {
        ImGui::TextDisabled("%s: no data yet", label);
        return;
    }
    std::vector<float> buf(history.begin(), history.end());
    ImGui::Text("%s", label);
    ImGui::PlotLines(("##" + std::string(label)).c_str(), buf.data(), static_cast<int>(buf.size()),
                      0, overlay, 0.0f, 100.0f, ImVec2(-1, 80));
}
} // namespace

void DrawMonitorPanel(AppState& state) {
    ImGui::TextWrapped("Real, measured system metrics (not simulated). Per-game FPS, frame time "
                        "and \"generated FPS\" fields stay blank until the Capture/Scaling/"
                        "Frame-Generation engines (Phase 2-4) are attached to a running game.");
    ImGui::Separator();

    ImGui::Text("CPU: %s", state.perf->CpuModel().empty() ? "N/A (not readable from the registry on this system)" : state.perf->CpuModel().c_str());

    char cpuOverlay[64];
    snprintf(cpuOverlay, sizeof(cpuOverlay), "%.1f%%", state.lastStats.systemCpuPercent);
    PlotHistory("CPU Utilization", state.perf->CpuHistory(), cpuOverlay);

    const double ramPercent = state.lastStats.totalRamBytes > 0
        ? (static_cast<double>(state.lastStats.usedRamBytes) / state.lastStats.totalRamBytes) * 100.0
        : 0.0;
    char ramOverlay[64];
    snprintf(ramOverlay, sizeof(ramOverlay), "%.1f%%", ramPercent);
    PlotHistory("RAM Utilization", state.perf->RamHistory(), ramOverlay);
    ImGui::TextDisabled("This application's memory use: %.0f MB", state.lastStats.processRamBytes / (1024.0 * 1024.0));

    const double vramPercent = state.lastStats.vramBudgetBytes > 0
        ? (static_cast<double>(state.lastStats.vramUsedBytes) / state.lastStats.vramBudgetBytes) * 100.0
        : 0.0;
    char vramOverlay[64];
    snprintf(vramOverlay, sizeof(vramOverlay), "%.1f%%", vramPercent);
    PlotHistory("VRAM Utilization (active adapter)", state.perf->VramHistory(), vramOverlay);

    if (state.lastStats.gpuUtilValid) {
        char gpuOverlay[64];
        snprintf(gpuOverlay, sizeof(gpuOverlay), "%.1f%%", state.lastStats.gpuUtilPercent);
        PlotHistory("GPU Utilization (3D engine, system-wide)", state.perf->GpuUtilHistory(), gpuOverlay);
    } else {
        ImGui::TextDisabled("GPU Utilization: N/A (the \"GPU Engine\" PDH counter is not available on this system)");
    }

    ImGui::Spacing();
    ImGui::Separator();

    {
        const int activeIdx = state.gpu.ActiveAdapterIndex();
        std::string gpuLabel = "Unknown";
        uint64_t dedicatedMB = 0;
        if (activeIdx >= 0 && activeIdx < static_cast<int>(state.gpu.Adapters().size())) {
            const auto& a = state.gpu.Adapters()[activeIdx];
            gpuLabel = std::string(a.description.begin(), a.description.end());
            dedicatedMB = a.dedicatedVideoMemoryBytes / (1024 * 1024);
        }
        ImGui::Text("Active GPU: %s (%llu MB dedicated VRAM)", gpuLabel.c_str(), static_cast<unsigned long long>(dedicatedMB));

        if (state.lastStats.vramBudgetBytes > 0) {
            ImGui::Text("VRAM: %.0f MB used / %.0f MB budget",
                        state.lastStats.vramUsedBytes / (1024.0 * 1024.0),
                        state.lastStats.vramBudgetBytes / (1024.0 * 1024.0));
        } else {
            ImGui::TextDisabled("VRAM: unavailable on this adapter/driver");
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    // Existing thermal and other sections ...
    // Add Performance Monitor (FPS) stats
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.45f, 0.75f, 1.0f, 1.0f), "Performance Monitor");
    const auto& ft = state.frameTimer;
    if (ft.SampleCount() > 0) {
        ImGui::Text("Avg FPS: %.1f", ft.AvgFps());
        ImGui::Text("1%% Low FPS: %.1f", ft.Low1PercentFps());
        ImGui::Text("Current Frame Time: %.2f ms", ft.LastFrameMs());
        ImGui::Text("Min FPS: %.1f", ft.MinFps());
        ImGui::Text("Max FPS: %.1f", ft.MaxFps());
        ImGui::Text("Samples recorded: %zu", ft.SampleCount());
    } else {
        ImGui::TextDisabled("No frame timing data yet (N/A)");
    }
    const ThermalSample& thermal = state.lastThermalSample;
    if (thermal.cpuTempValid) {
        ImGui::Text("CPU Temperature: %.1f degC (WMI MSAcpi_ThermalZoneTemperature)", thermal.cpuTempCelsius);
    } else {
        ImGui::TextDisabled("CPU Temperature: N/A (not exposed by this system's firmware/driver via WMI)");
    }
    ImGui::TextDisabled("GPU Temperature: N/A (requires vendor-specific NVIDIA NVAPI / AMD ADL; not used by this app)");
    ImGui::Text("Thermal-pressure fallback signal (utilization-based): %.0f%%%s",
                thermal.utilizationPressure * 100.0,
                thermal.sustainedHighLoad ? "  -- sustained high load" : "");

    const bool liveRunning = state.frameGenEngine && state.frameGenEngine->IsEnabled();
    const FrameGenStats fgStats = state.frameGenEngine ? state.frameGenEngine->GetStats() : FrameGenStats{};
    const bool capturingReal = state.captureEngine && state.captureEngine->IsCapturing();

    if (liveRunning && capturingReal) {
        ImGui::TextWrapped("Frame Generation live-engine metrics below are real, measured numbers from a REAL "
                            "captured window (%s) -- see the Game Library tab.", state.captureEngine->TargetWindowTitle().c_str());
    } else if (liveRunning) {
        ImGui::TextWrapped("Frame Generation live-engine metrics below are real, measured numbers from the "
                            "synthetic test-pattern source (see the Frame Generation tab). Start a real "
                            "capture from the Game Library tab to see these same real metrics against an "
                            "actual captured window instead.");
    } else {
        ImGui::TextWrapped("These fields stay blank until the Frame Generation tab's Live Engine is enabled, "
                            "either against the synthetic test source or (Game Library tab) a real captured window.");
    }

    ImGui::Columns(3, "fps_cols", false);
    ImGui::Text("Source (Original) FPS");
    if (liveRunning) ImGui::Text("%.1f", fgStats.sourceFps); else ImGui::TextDisabled("N/A (Phase 2)");
    ImGui::NextColumn();
    ImGui::Text("Generated FPS");
    if (liveRunning) ImGui::Text("%.1f", fgStats.generatedFps); else ImGui::TextDisabled("N/A (disabled)");
    ImGui::NextColumn();
    ImGui::Text("Displayed FPS");
    if (liveRunning) ImGui::Text("%.1f", fgStats.displayedFps); else ImGui::TextDisabled("N/A (Phase 2)");
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Real, independent measurement of THIS APP'S OWN window present rate while Live "
                           "Engine is on (tied to actual IDXGISwapChain::Present calls) -- not a derived "
                           "multiple of Generated FPS. It is a stand-in for a captured game's actual displayed-"
                           "frame rate, which needs the Capture Engine's own presenter to measure for real.");
    }
    ImGui::Columns(1);

    if (liveRunning) {
        ImGui::Spacing();
        ImGui::Columns(3, "fg_cols_minmax", false);
        ImGui::Text("Avg Displayed FPS"); ImGui::Text("%.1f", fgStats.avgDisplayedFpsRunning);
        ImGui::NextColumn();
        ImGui::Text("Min Displayed FPS"); ImGui::Text("%.1f", fgStats.minDisplayedFpsRunning);
        ImGui::NextColumn();
        ImGui::Text("Max Displayed FPS"); ImGui::Text("%.1f", fgStats.maxDisplayedFpsRunning);
        ImGui::Columns(1);
        if (ImGui::SmallButton("Reset Stats")) {
            state.frameGenEngine->ResetRunningFpsStats();
        }

        {
            const auto& ftHistory = state.frameGenEngine->FrameTimeHistoryMs();
            if (!ftHistory.empty()) {
                std::vector<float> buf(ftHistory.begin(), ftHistory.end());
                char overlay[64];
                snprintf(overlay, sizeof(overlay), "%.2f ms", fgStats.lastFrameTimeMs);
                ImGui::Text("Frame Time (ms)");
                const float maxMs = *std::max_element(buf.begin(), buf.end());
                ImGui::PlotLines("##frametime", buf.data(), static_cast<int>(buf.size()), 0, overlay, 0.0f,
                                  std::max(maxMs * 1.2f, 1.0f), ImVec2(-1, 80));
            }
        }

        ImGui::Spacing();
        ImGui::Columns(3, "fg_cols", false);
        ImGui::Text("Frame Time");         ImGui::Text("%.2f ms", fgStats.lastFrameTimeMs);
        ImGui::NextColumn();
        ImGui::Text("Motion Est. GPU Time"); ImGui::Text("%.2f ms", fgStats.motionEstimationGpuMs);
        ImGui::NextColumn();
        ImGui::Text("Interpolation GPU Time"); ImGui::Text("%.2f ms", fgStats.interpolationGpuMs);
        ImGui::Columns(1);

        ImGui::Spacing();
        ImGui::Columns(3, "fg_cols2", false);
        ImGui::Text("Frames Generated");   ImGui::Text("%llu", static_cast<unsigned long long>(fgStats.framesGenerated));
        ImGui::NextColumn();
        ImGui::Text("Dropped Frames");     ImGui::Text("%llu", static_cast<unsigned long long>(fgStats.droppedFrames));
        ImGui::NextColumn();
        ImGui::Text("Detected Refresh Rate");
        const double hz = state.frameGenEngine->DetectedRefreshHz();
        if (hz > 0.0) ImGui::Text("%.0f Hz", hz); else ImGui::TextDisabled("unknown");
        ImGui::Columns(1);

        ImGui::Spacing();
        ImGui::Columns(2, "fg_cols3", false);
        ImGui::Text("GPU Submission Queue Depth");
        ImGui::Text("%llu / %zu in-flight", static_cast<unsigned long long>(fgStats.queueDepth), FrameScheduler::kMaxQueueDepth);
        ImGui::NextColumn();
        ImGui::Text("Auto Performance Management");
        ImGui::Text("%s", (state.dynamicPerfManager && state.dynamicPerfManager->AutoEnabled()) ? "Enabled (see Frame Generation tab)" : "Disabled");
        ImGui::Columns(1);

        ImGui::Spacing();
        ImGui::Columns(3, "fg_phase8", false);
        ImGui::Text("1% Low Frame Time"); ImGui::Text("%.2f ms (measured)", fgStats.onePercentLowFrameTimeMs);
        ImGui::NextColumn();
        ImGui::Text("Frame-Time Variance"); ImGui::Text("%.2f ms^2 (measured)", fgStats.frameTimeVarianceMs);
        ImGui::NextColumn();
        ImGui::Text("Estimated End-to-End Latency"); ImGui::Text("%.2f ms (estimate)", fgStats.estimatedLatencyMs);
        ImGui::Columns(1);

        ImGui::Spacing();
        ImGui::Columns(3, "fg_phase8_counters", false);
        ImGui::Text("Late Frames"); ImGui::Text("%llu", static_cast<unsigned long long>(fgStats.lateFrames));
        ImGui::NextColumn();
        ImGui::Text("Duplicate Frames"); ImGui::Text("%llu", static_cast<unsigned long long>(fgStats.duplicateFrames));
        ImGui::NextColumn();
        ImGui::Text("CPU Processing Time"); ImGui::Text("%.2f ms (measured)", fgStats.cpuProcessingMs);
        ImGui::Columns(1);

        ImGui::Spacing();
        ImGui::Columns(2, "fg_phase9_memory", false);
        ImGui::Text("Estimated FrameGen Texture Memory");
        ImGui::Text("%.1f MB (estimated)", fgStats.estimatedOwnedTextureBytes / (1024.0 * 1024.0));
        ImGui::NextColumn();
        ImGui::Text("GPU Memory Pressure");
        if (fgStats.gpuMemoryPressurePercent > 0.0)
            ImGui::Text("%.1f%% (measured budget usage)", fgStats.gpuMemoryPressurePercent);
        else
            ImGui::TextDisabled("N/A");
        ImGui::Columns(1);
        if (state.scalingEngine) {
            ImGui::Text("Estimated Scaling Output: %.1f MB (estimated)",
                        state.scalingEngine->EstimatedOutputTextureBytes() / (1024.0 * 1024.0));
            ImGui::Text("Estimated Scaling Pool: %.1f MB (estimated)",
                        state.scalingEngine->EstimatedPoolBytes() / (1024.0 * 1024.0));
            ImGui::Text("GPU Device: %s",
                        state.gpu.Device() && state.gpu.Device()->GetDeviceRemovedReason() == S_OK
                            ? "Healthy" : "Removed/Unavailable");
            if (state.scalingEngine->GpuTimingAvailable() && state.scalingEngine->LastGpuExecutionMs() >= 0.0) {
                ImGui::Text("Scaling GPU Execution: %.3f ms (measured)", state.scalingEngine->LastGpuExecutionMs());
            } else {
                ImGui::TextDisabled("Scaling GPU Execution: N/A");
            }
            ImGui::Text("Scaling CPU Submission: %.3f ms", state.scalingEngine->LastCpuSubmissionMs());
            ImGui::Text("Texture Pool Reuses: %llu", static_cast<unsigned long long>(state.scalingEngine->PoolReuseCount()));
            ImGui::Text("Resource Trims: %llu",
                        static_cast<unsigned long long>(state.scalingEngine->ResourceTrimCount()));
            ImGui::Text("Allocation Failures: %llu",
                        static_cast<unsigned long long>(state.scalingEngine->AllocationFailureCount()));
        }
        ImGui::Text("Device Recovery Events: %llu",
                    static_cast<unsigned long long>(state.deviceRecoveryCount));
        if (state.presenter && state.presenter->IsOpen()) {
            if (state.presenter->LastGpuExecutionMs() >= 0.0)
                ImGui::Text("Presenter GPU Execution: %.3f ms (measured)", state.presenter->LastGpuExecutionMs());
            else
                ImGui::TextDisabled("Presenter GPU Execution: N/A");
            ImGui::Text("Presenter CPU Submission: %.3f ms", state.presenter->LastCpuSubmissionMs());
        }

        if (!fgStats.autoAdjustReason.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.2f, 1.0f), "Auto-adjusted: %s", fgStats.autoAdjustReason.c_str());
        } else if (!state.lastAutoPerfReason.empty()) {
            ImGui::Spacing();
            ImGui::TextDisabled("Last automatic change: %s", state.lastAutoPerfReason.c_str());
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.45f, 0.75f, 1.0f, 1.0f), "Session History");

    if (state.perfHistory.SessionActive()) {
        ImGui::Text("Recording session: %s (%.0fs so far)", state.perfHistory.CurrentSessionGameName().c_str(),
                    state.perfHistory.CurrentSessionDurationSeconds());
    } else {
        ImGui::TextDisabled("Not currently recording -- a session runs for as long as the Live Engine "
                             "(Frame Generation tab) is enabled.");
    }

    const auto& records = state.perfHistory.Records();
    if (!records.empty()) {
        if (ImGui::BeginTable("session_history", 8,
                               ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                               ImVec2(0, 160))) {
            ImGui::TableSetupColumn("Game");
            ImGui::TableSetupColumn("Date");
            ImGui::TableSetupColumn("Duration");
            ImGui::TableSetupColumn("Avg Source FPS");
            ImGui::TableSetupColumn("Avg Displayed FPS");
            ImGui::TableSetupColumn("Peak VRAM");
            ImGui::TableSetupColumn("Avg GPU Util");
            ImGui::TableSetupColumn("Dropped");
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableHeadersRow();
            for (auto it = records.rbegin(); it != records.rend(); ++it) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(it->gameName.c_str());
                ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(FormatSessionDate(it->startUnixSeconds).c_str());
                ImGui::TableSetColumnIndex(2); ImGui::Text("%.0fs", it->durationSeconds);
                ImGui::TableSetColumnIndex(3); ImGui::Text("%.1f", it->avgSourceFps);
                ImGui::TableSetColumnIndex(4); ImGui::Text("%.1f", it->avgDisplayedFps);
                ImGui::TableSetColumnIndex(5); ImGui::Text("%.0f MB", it->peakVramUsedBytes / (1024.0 * 1024.0));
                ImGui::TableSetColumnIndex(6);
                if (it->gpuUtilEverValid) ImGui::Text("%.0f%%", it->avgGpuUtilPercent); else ImGui::TextDisabled("N/A");
                ImGui::TableSetColumnIndex(7); ImGui::Text("%llu", static_cast<unsigned long long>(it->droppedFrames));
            }
            ImGui::EndTable();
        }
    } else {
        ImGui::TextDisabled("No completed sessions yet.");
    }

    ImGui::Spacing();
    if (ImGui::Button("Export CSV...")) {
        const std::wstring path = PickCsvSavePath();
        if (!path.empty()) {
            state.perfHistory.ExportCsv(path);
        }
    }
    ImGui::SameLine();
    if (!records.empty()) {
        if (ImGui::Button("Clear History")) {
            state.perfHistory.ClearHistory();
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.45f, 0.75f, 1.0f, 1.0f), "Synthetic Benchmark History");
    const auto& benchmarks = state.benchmarkHistory.Results();
    if (!benchmarks.empty()) {
        if (ImGui::BeginTable("benchmark_history", 8,
                               ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                               ImVec2(0, 160))) {
            ImGui::TableSetupColumn("GPU");
            ImGui::TableSetupColumn("Size");
            ImGui::TableSetupColumn("Algorithm");
            ImGui::TableSetupColumn("Average");
            ImGui::TableSetupColumn("Median");
            ImGui::TableSetupColumn("Min");
            ImGui::TableSetupColumn("Max");
            ImGui::TableSetupColumn("StdDev");
            ImGui::TableHeadersRow();
            for (auto it = benchmarks.rbegin(); it != benchmarks.rend(); ++it) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(it->gpuName.c_str());
                ImGui::TableSetColumnIndex(1); ImGui::Text("%ux%u", it->width, it->height);
                ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(it->scalingAlgorithm.c_str());
                ImGui::TableSetColumnIndex(3); ImGui::Text("%.3f ms", it->averageMs);
                ImGui::TableSetColumnIndex(4); ImGui::Text("%.3f ms", it->medianMs);
                ImGui::TableSetColumnIndex(5); ImGui::Text("%.3f ms", it->minimumMs);
                ImGui::TableSetColumnIndex(6); ImGui::Text("%.3f ms", it->maximumMs);
                ImGui::TableSetColumnIndex(7); ImGui::Text("%.3f ms", it->standardDeviationMs);
            }
            ImGui::EndTable();
        }
    } else {
        ImGui::TextDisabled("No synthetic benchmark sessions recorded.");
    }
    if (ImGui::Button("Export Benchmark CSV...")) {
        wchar_t fileBuf[MAX_PATH] = L"lsalt_benchmark_history.csv";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.lpstrFilter = L"CSV Files (*.csv)\0*.csv\0All Files\0*.*\0";
        ofn.lpstrFile = fileBuf;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"csv";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (GetSaveFileNameW(&ofn)) state.benchmarkHistory.ExportCsv(fileBuf);
    }
    ImGui::SameLine();
    if (!benchmarks.empty() && ImGui::Button("Clear Benchmark History")) {
        state.benchmarkHistory.Clear();
    }
}

} // namespace lsalt
