#include "BenchmarkRunner.h"
#include "../profiles/GameProfile.h"
#include "../framegen/FramePacing.h"
#include "../core/Logger.h"
#include <algorithm>
#include <numeric>
#include <cmath>
#include <chrono>
#include <ctime>
#include <stdexcept>

namespace lsalt {

// ==================== SyntheticSource ====================
SyntheticSource::SyntheticSource(float targetFps)
    : m_targetFps(targetFps) {}

void SyntheticSource::Start() {
    if (m_running.exchange(true)) return; // already running
    m_thread = std::thread(&SyntheticSource::ThreadLoop, this);
}

void SyntheticSource::Stop() {
    if (!m_running.exchange(false)) return; // not running
    if (m_thread.joinable())
        m_thread.join();
}

double SyntheticSource::GetLastFrameTime() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lastFrameTime;
}

void SyntheticSource::ThreadLoop() {
    const double framePeriod = 1.0 / static_cast<double>(m_targetFps);
    while (m_running) {
        auto start = std::chrono::high_resolution_clock::now();
        // Simulate rendering work – very light sleep.
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        auto end = std::chrono::high_resolution_clock::now();
        std::chrono::duration<double> elapsed = end - start;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_lastFrameTime = elapsed.count();
        }
        double remaining = framePeriod - elapsed.count();
        if (remaining > 0)
            std::this_thread::sleep_for(std::chrono::duration<double>(remaining));
    }
}

// ==================== BenchmarkRunner ====================
BenchmarkRunner::BenchmarkRunner()
    : m_source(60.f) {}

BenchmarkRunner::~BenchmarkRunner() {
    Stop();
}

// Helper to compute statistics – testable.
BenchmarkRunner::Stats BenchmarkRunner::ComputeStats(const std::vector<double>& samples) {
    Stats s;
    std::vector<double> sorted;
    sorted.reserve(samples.size());
    for (double v : samples) {
        if (std::isfinite(v) && v > 0.0) sorted.push_back(v); // NaN/inf/non-positive are not frame times
    }
    if (sorted.empty()) return s; // all fields stay -1.0
    s.sampleCount = sorted.size();
    double sum = std::accumulate(sorted.begin(), sorted.end(), 0.0);
    s.averageMs = sum / sorted.size();
    std::sort(sorted.begin(), sorted.end());
    s.medianMs = sorted[sorted.size() / 2];
    s.minMs = sorted.front();
    s.maxMs = sorted.back();
    double var = 0.0;
    for (double v : sorted) {
        double d = v - s.averageMs;
        var += d * d;
    }
    s.stddevMs = std::sqrt(var / sorted.size());
    return s;
}

void BenchmarkRunner::Start(const GameProfile& profile, const Config& cfg) {
    if (IsRunning()) return; // prevent concurrent runs
    // A previous run's worker clears m_running as its last act, so this returns promptly.
    // Without it, assigning a new std::thread over a joinable one calls std::terminate.
    if (m_thread.joinable())
        m_thread.join();
    m_config = cfg;
    m_currentIteration = 0;
    m_cancelRequested = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_frameTimes.clear();
    }
    float targetFps = static_cast<float>(profile.fpsLimit > 0 ? profile.fpsLimit : 60);
    m_source.SetTargetFps(targetFps);
    m_state.store(BenchmarkState::Running);
    m_running = true;
    m_thread = std::thread(&BenchmarkRunner::RunLoop, this, profile);
}

void BenchmarkRunner::Stop() {
    // Only requests cancellation; the worker alone finalises the run, so a cancel can never
    // finalise it a second time or race the worker for the synthetic source.
    if (IsRunning())
        m_cancelRequested = true;
    if (m_thread.joinable())
        m_thread.join();
}

bool BenchmarkRunner::IsRunning() const {
    return m_running.load();
}

void BenchmarkRunner::RunLoop(const GameProfile& /*profile*/) {
    BenchmarkState outcome = BenchmarkState::Completed;
    try {
        if (m_config.forceFailure)
            throw std::runtime_error("forced failure (test hook)");
        int total = m_config.warmupIterations + m_config.benchmarkIterations;
        for (int i = 0; i < total && !m_cancelRequested; ++i) {
            m_currentIteration = i + 1; // 1‑based for UI
            m_source.Start();
            int frames = 0;
            while (frames < m_config.framesPerIteration && !m_cancelRequested) {
                double ft = m_source.GetLastFrameTime();
                if (ft > 0.0) {
                    if (i >= m_config.warmupIterations) {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_frameTimes.push_back(ft * 1000.0); // ms
                    }
                    ++frames;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            m_source.Stop();
        }
        if (m_cancelRequested)
            outcome = BenchmarkState::Cancelled;
    } catch (const std::exception& e) {
        Logger::Instance().Error("BenchmarkRunner", std::string("Benchmark run failed: ") + e.what());
        outcome = BenchmarkState::Failed;
    } catch (...) {
        Logger::Instance().Error("BenchmarkRunner", "Benchmark run failed with an unknown exception.");
        outcome = BenchmarkState::Failed;
    }
    m_source.Stop(); // no-op unless an exception skipped the per-iteration Stop
    FinishRun(outcome);
}

void BenchmarkRunner::FinishRun(BenchmarkState outcome) {
    if (outcome == BenchmarkState::Failed) {
        // Whatever was sampled before a failure is not a trustworthy result.
        std::lock_guard<std::mutex> lock(m_mutex);
        m_frameTimes.clear();
    }
    const bool hasSamples = ComputeResult();
    if (outcome == BenchmarkState::Completed && !hasSamples) {
        Logger::Instance().Warn("BenchmarkRunner", "Benchmark finished without any valid frame-time samples.");
        outcome = BenchmarkState::Failed;
    }
    if (outcome == BenchmarkState::Completed && m_config.persistResult) {
        try {
            // A fresh instance re-reads the file, so an entry cleared elsewhere (the UI's
            // Clear History) is not written back from a stale in-memory copy.
            BenchmarkHistory history;
            history.Add(LatestResult());
        } catch (const std::exception& e) {
            Logger::Instance().Error("BenchmarkRunner", std::string("Failed to save benchmark: ") + e.what());
        }
    }
    // Statistics are already published; only now may observers see the terminal state,
    // and IsRunning() flips last so "not running" implies state and result are final.
    m_state.store(outcome);
    m_running = false;
}

bool BenchmarkRunner::ComputeResult() {
    ++m_computeCount;
    std::lock_guard<std::mutex> lock(m_mutex);
    const Stats stats = ComputeStats(m_frameTimes);
    BenchmarkResult r; // fresh, so nothing stale survives from a previous run
    r.averageMs = stats.averageMs;
    r.medianMs = stats.medianMs;
    r.minimumMs = stats.minMs;
    r.maximumMs = stats.maxMs;
    r.standardDeviationMs = stats.stddevMs;
    // Populate placeholder fields.
    r.unixSeconds = static_cast<int64_t>(std::time(nullptr));
    r.gpuName = "Synthetic";
    r.width = 1920;
    r.height = 1080;
    r.scalingAlgorithm = "Synthetic";
    r.qualityPreset = "Synthetic";
    r.sharpening = "None";
    r.frameGenSettings = "Synthetic";
    r.gpuExecutionMs = -1.0;
    r.cpuProcessingMs = -1.0;
    m_result = r;
    return stats.sampleCount > 0;
}

} // namespace lsalt
