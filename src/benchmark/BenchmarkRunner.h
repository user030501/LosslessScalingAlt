#pragma once

#include <vector>
#include <atomic>
#include <thread>
#include <mutex>
#include "../profiles/BenchmarkHistory.h"
#include "../profiles/GameProfile.h"

namespace lsalt {

// Simple synthetic source placeholder – generates timestamps at a target FPS.
class SyntheticSource {
public:
    SyntheticSource(float targetFps = 60.f);
    void Start();
    void Stop();
    // Returns duration (seconds) of the last generated frame.
    double GetLastFrameTime() const;
    // Changes the simulated frame rate. Only valid while stopped.
    void SetTargetFps(float targetFps) { m_targetFps = targetFps; }
private:
    float m_targetFps;
    std::atomic<bool> m_running{false};
    std::thread m_thread;
    mutable std::mutex m_mutex;
    double m_lastFrameTime{0.0};
    void ThreadLoop();
};

// BenchmarkRunner drives a SyntheticSource, gathers timestamps via FramePacing,
// computes statistics and stores the result in BenchmarkHistory.

// Execution state of the benchmark runner.
enum class BenchmarkState {
    Idle,
    Running,
    Completed,
    Cancelled,
    Failed
};

// Duplicate definition removed
class BenchmarkRunner {
public:
    struct Config {
        int warmupIterations = 1;      // how many warm‑up runs (discarded)
        int benchmarkIterations = 5;  // number of measured runs
        int framesPerIteration = 100; // synthetic frames per iteration
        bool forceFailure = false;    // test‑only: force exception in RunLoop
        bool persistResult = true;    // test‑only opt-out: skip writing a Completed run to BenchmarkHistory
    };

    // Aggregate statistics over a set of frame-time samples (in milliseconds).
    // Every field is -1.0 ("not available") when there were no valid samples.
    struct Stats {
        double averageMs = -1.0;
        double medianMs = -1.0;
        double minMs = -1.0;
        double maxMs = -1.0;
        double stddevMs = -1.0;
        std::size_t sampleCount = 0; // valid samples the statistics were computed from
    };

    BenchmarkRunner();
    ~BenchmarkRunner();

    // Begins an asynchronous benchmark run with the given profile settings and configuration.
    void Start(const GameProfile& profile, const Config& cfg = Config());
    // Cancels a run in progress (no-op when idle) and blocks until the worker has finished.
    void Stop();
    // True until the run has been fully finalised: once this returns false, GetState() and
    // LatestResult() describe the finished run.
    bool IsRunning() const;
    BenchmarkState GetState() const { return m_state.load(); }

    // UI helpers – expose current progress and the latest computed result.
    int CurrentIteration() const { return m_currentIteration.load(); }
    int TotalIterations() const { return m_config.benchmarkIterations; }
    int WarmupIterations() const { return m_config.warmupIterations; }
    // Returned by value: the worker publishes the result while the UI may be reading it.
    BenchmarkResult LatestResult() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_result;
    }
    // How many times a result has been computed across all runs; one per finished run.
    int ResultComputeCount() const { return m_computeCount.load(); }

    // Statistics over the valid (finite, > 0) samples. Public so the formulas are testable.
    static Stats ComputeStats(const std::vector<double>& samples);

private:
    void RunLoop(const GameProfile& profile);
    // Computes and publishes m_result from m_frameTimes. Returns false if there were no valid samples.
    bool ComputeResult();
    // Single exit point of a run, called once per Start() by the worker thread.
    void FinishRun(BenchmarkState outcome);

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancelRequested{false};
    std::atomic<BenchmarkState> m_state{BenchmarkState::Idle};
    std::thread m_thread;
    SyntheticSource m_source;
    std::vector<double> m_frameTimes; // aggregated across measured iterations
    BenchmarkResult m_result;
    mutable std::mutex m_mutex;       // guards m_frameTimes and m_result
    Config m_config;
    std::atomic<int> m_currentIteration{0}; // 1‑based while running, includes warm‑up + measured
    std::atomic<int> m_computeCount{0};
};

} // namespace lsalt
