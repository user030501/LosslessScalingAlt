#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <thread>
#include <vector>

#include "benchmark/BenchmarkRunner.h"

using lsalt::BenchmarkRunner;
using lsalt::BenchmarkState;
using lsalt::GameProfile;

namespace {

constexpr auto kTimeout = std::chrono::seconds(15);

bool WaitUntil(const std::function<bool()>& pred) {
    const auto deadline = std::chrono::steady_clock::now() + kTimeout;
    while (!pred()) {
        if (std::chrono::steady_clock::now() > deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

GameProfile FastProfile() {
    GameProfile p;
    p.fpsLimit = 240; // short synthetic frame period keeps the runs quick
    return p;
}

// Finishes on its own after (warmup + 2) iterations of 5 frames: 10 measured samples.
BenchmarkRunner::Config QuickConfig() {
    BenchmarkRunner::Config c;
    c.warmupIterations = 1;
    c.benchmarkIterations = 2;
    c.framesPerIteration = 5;
    c.persistResult = false; // tests must never write the user's real benchmark history
    return c;
}

// Cannot finish by itself within any test; measured samples start after the first iteration.
BenchmarkRunner::Config EndlessConfig(int warmup) {
    BenchmarkRunner::Config c;
    c.warmupIterations = warmup;
    c.benchmarkIterations = 100000;
    c.framesPerIteration = 5;
    c.persistResult = false;
    return c;
}

void ExpectNotAvailable(const lsalt::BenchmarkResult& r) {
    EXPECT_EQ(r.averageMs, -1.0);
    EXPECT_EQ(r.medianMs, -1.0);
    EXPECT_EQ(r.minimumMs, -1.0);
    EXPECT_EQ(r.maximumMs, -1.0);
    EXPECT_EQ(r.standardDeviationMs, -1.0);
}

void ExpectValidStatistics(const lsalt::BenchmarkResult& r) {
    EXPECT_GT(r.averageMs, 0.0);
    EXPECT_GT(r.medianMs, 0.0);
    EXPECT_GT(r.minimumMs, 0.0);
    EXPECT_GE(r.maximumMs, r.minimumMs);
    EXPECT_GE(r.averageMs, r.minimumMs);
    EXPECT_LE(r.averageMs, r.maximumMs);
    EXPECT_GE(r.medianMs, r.minimumMs);
    EXPECT_LE(r.medianMs, r.maximumMs);
    EXPECT_GE(r.standardDeviationMs, 0.0);
}

} // namespace

// ---------------------------------------------------------------- ComputeStats

TEST(BenchmarkComputeStats, KnownSamples) {
    const auto s = BenchmarkRunner::ComputeStats({1.0, 2.0, 3.0, 4.0});
    EXPECT_EQ(s.sampleCount, 4u);
    EXPECT_DOUBLE_EQ(s.averageMs, 2.5);
    EXPECT_DOUBLE_EQ(s.medianMs, 3.0); // existing formula: sorted[n / 2]
    EXPECT_DOUBLE_EQ(s.minMs, 1.0);
    EXPECT_DOUBLE_EQ(s.maxMs, 4.0);
    EXPECT_NEAR(s.stddevMs, std::sqrt(1.25), 1e-12); // population standard deviation
}

TEST(BenchmarkComputeStats, SingleSample) {
    const auto s = BenchmarkRunner::ComputeStats({7.5});
    EXPECT_EQ(s.sampleCount, 1u);
    EXPECT_DOUBLE_EQ(s.averageMs, 7.5);
    EXPECT_DOUBLE_EQ(s.medianMs, 7.5);
    EXPECT_DOUBLE_EQ(s.minMs, 7.5);
    EXPECT_DOUBLE_EQ(s.maxMs, 7.5);
    EXPECT_DOUBLE_EQ(s.stddevMs, 0.0);
}

TEST(BenchmarkComputeStats, UnsortedInputDoesNotChangeResult) {
    const auto a = BenchmarkRunner::ComputeStats({3.0, 1.0, 4.0, 2.0});
    const auto b = BenchmarkRunner::ComputeStats({1.0, 2.0, 3.0, 4.0});
    EXPECT_DOUBLE_EQ(a.averageMs, b.averageMs);
    EXPECT_DOUBLE_EQ(a.medianMs, b.medianMs);
    EXPECT_DOUBLE_EQ(a.stddevMs, b.stddevMs);
}

TEST(BenchmarkComputeStats, EmptyIsNotAvailable) {
    const auto s = BenchmarkRunner::ComputeStats({});
    EXPECT_EQ(s.sampleCount, 0u);
    EXPECT_EQ(s.averageMs, -1.0);
    EXPECT_EQ(s.medianMs, -1.0);
    EXPECT_EQ(s.minMs, -1.0);
    EXPECT_EQ(s.maxMs, -1.0);
    EXPECT_EQ(s.stddevMs, -1.0);
}

TEST(BenchmarkComputeStats, InvalidSamplesAreIgnored) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const auto s = BenchmarkRunner::ComputeStats({nan, inf, -inf, -1.0, 0.0, 2.0, 4.0});
    EXPECT_EQ(s.sampleCount, 2u);
    EXPECT_DOUBLE_EQ(s.averageMs, 3.0);
    EXPECT_DOUBLE_EQ(s.minMs, 2.0);
    EXPECT_DOUBLE_EQ(s.maxMs, 4.0);
}

TEST(BenchmarkComputeStats, OnlyInvalidSamplesIsNotAvailable) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto s = BenchmarkRunner::ComputeStats({nan, -2.0, 0.0});
    EXPECT_EQ(s.sampleCount, 0u);
    EXPECT_EQ(s.averageMs, -1.0);
    EXPECT_EQ(s.stddevMs, -1.0);
}

// ------------------------------------------------------------------- Lifecycle

TEST(BenchmarkRunnerLifecycle, IdleBeforeAnyRun) {
    BenchmarkRunner runner;
    EXPECT_FALSE(runner.IsRunning());
    EXPECT_EQ(runner.GetState(), BenchmarkState::Idle);
    EXPECT_EQ(runner.ResultComputeCount(), 0);
    runner.Stop(); // nothing to stop
    EXPECT_EQ(runner.GetState(), BenchmarkState::Idle);
    EXPECT_EQ(runner.ResultComputeCount(), 0);
}

TEST(BenchmarkRunnerLifecycle, NaturalCompletionPopulatesStatistics) {
    BenchmarkRunner runner;
    runner.Start(FastProfile(), QuickConfig());
    ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));

    EXPECT_EQ(runner.GetState(), BenchmarkState::Completed);
    EXPECT_EQ(runner.ResultComputeCount(), 1);
    const auto r = runner.LatestResult();
    ExpectValidStatistics(r);
    EXPECT_EQ(r.gpuExecutionMs, -1.0); // unchanged placeholders
    EXPECT_EQ(r.cpuProcessingMs, -1.0);
    EXPECT_GT(r.unixSeconds, 0);
}

TEST(BenchmarkRunnerLifecycle, StatisticsArePublishedBeforeCompletedIsVisible) {
    BenchmarkRunner runner;
    runner.Start(FastProfile(), QuickConfig());
    ASSERT_TRUE(WaitUntil([&] { return runner.GetState() != BenchmarkState::Running; }));

    // The moment Completed is observable the result must already be final, even though
    // IsRunning() may not have flipped yet.
    EXPECT_EQ(runner.GetState(), BenchmarkState::Completed);
    EXPECT_EQ(runner.ResultComputeCount(), 1);
    ExpectValidStatistics(runner.LatestResult());
}

TEST(BenchmarkRunnerLifecycle, NotRunningImpliesFinalStateAndResult) {
    BenchmarkRunner runner;
    runner.Start(FastProfile(), QuickConfig());
    ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));
    const auto first = runner.LatestResult();

    // Nothing may change once the runner reports it is no longer running.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const auto later = runner.LatestResult();
    EXPECT_EQ(runner.GetState(), BenchmarkState::Completed);
    EXPECT_EQ(first.averageMs, later.averageMs);
    EXPECT_EQ(first.medianMs, later.medianMs);
    EXPECT_EQ(first.unixSeconds, later.unixSeconds);
    EXPECT_EQ(runner.ResultComputeCount(), 1);
}

TEST(BenchmarkRunnerLifecycle, StopAfterNaturalCompletionDoesNotRecompute) {
    BenchmarkRunner runner;
    runner.Start(FastProfile(), QuickConfig());
    ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));
    const auto before = runner.LatestResult();

    runner.Stop();
    runner.Stop();

    EXPECT_EQ(runner.GetState(), BenchmarkState::Completed); // a late Stop must not turn it into Cancelled
    EXPECT_EQ(runner.ResultComputeCount(), 1);
    EXPECT_EQ(runner.LatestResult().averageMs, before.averageMs);
}

TEST(BenchmarkRunnerLifecycle, ManualCancelKeepsPartialStatistics) {
    BenchmarkRunner runner;
    runner.Start(FastProfile(), EndlessConfig(/*warmup=*/0));
    // Iteration 2 has begun, so iteration 1 recorded its 5 measured samples.
    ASSERT_TRUE(WaitUntil([&] { return runner.CurrentIteration() >= 2; }));

    runner.Stop();

    EXPECT_FALSE(runner.IsRunning());
    EXPECT_EQ(runner.GetState(), BenchmarkState::Cancelled);
    EXPECT_EQ(runner.ResultComputeCount(), 1);
    ExpectValidStatistics(runner.LatestResult());

    runner.Stop(); // repeated Stop is harmless
    EXPECT_EQ(runner.GetState(), BenchmarkState::Cancelled);
    EXPECT_EQ(runner.ResultComputeCount(), 1);
}

TEST(BenchmarkRunnerLifecycle, CancelBeforeAnySampleIsNotAvailable) {
    BenchmarkRunner runner;
    // Still inside the (discarded) warm-up when cancelled, so no sample is ever recorded.
    runner.Start(FastProfile(), EndlessConfig(/*warmup=*/100000));
    runner.Stop();

    EXPECT_FALSE(runner.IsRunning());
    EXPECT_EQ(runner.GetState(), BenchmarkState::Cancelled);
    EXPECT_EQ(runner.ResultComputeCount(), 1);
    ExpectNotAvailable(runner.LatestResult());
}

TEST(BenchmarkRunnerLifecycle, NewRunReplacesPreviousResultCompletely) {
    BenchmarkRunner runner;
    runner.Start(FastProfile(), QuickConfig());
    ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));
    ExpectValidStatistics(runner.LatestResult());

    runner.Start(FastProfile(), EndlessConfig(/*warmup=*/100000));
    runner.Stop();

    // No field of the earlier, valid result may leak into the cancelled run's result.
    ExpectNotAvailable(runner.LatestResult());
    EXPECT_EQ(runner.ResultComputeCount(), 2);
}

TEST(BenchmarkRunnerLifecycle, CanStartAgainAfterNaturalCompletion) {
    BenchmarkRunner runner;
    for (int run = 1; run <= 3; ++run) {
        runner.Start(FastProfile(), QuickConfig());
        ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); })) << "run " << run;
        EXPECT_EQ(runner.GetState(), BenchmarkState::Completed) << "run " << run;
        EXPECT_EQ(runner.ResultComputeCount(), run); // exactly one computation per run
        ExpectValidStatistics(runner.LatestResult());
    }
}

TEST(BenchmarkRunnerLifecycle, DestroyingAfterNaturalCompletionIsSafe) {
    {
        BenchmarkRunner runner;
        runner.Start(FastProfile(), QuickConfig());
        ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));
    } // a never-joined worker thread would make this destructor call std::terminate
    SUCCEED();
}

TEST(BenchmarkRunnerLifecycle, DestroyingWhileRunningCancelsAndJoins) {
    {
        BenchmarkRunner runner;
        runner.Start(FastProfile(), EndlessConfig(/*warmup=*/0));
        ASSERT_TRUE(WaitUntil([&] { return runner.CurrentIteration() >= 1; }));
    }
    SUCCEED();
}

TEST(BenchmarkRunnerLifecycle, StartWhileRunningIsIgnored) {
    BenchmarkRunner runner;
    runner.Start(FastProfile(), EndlessConfig(/*warmup=*/0));
    ASSERT_TRUE(runner.IsRunning());

    BenchmarkRunner::Config other = QuickConfig();
    other.benchmarkIterations = 3;
    runner.Start(FastProfile(), other);
    EXPECT_EQ(runner.TotalIterations(), 100000); // first run's configuration is untouched

    runner.Stop();
    EXPECT_EQ(runner.GetState(), BenchmarkState::Cancelled);
    EXPECT_EQ(runner.ResultComputeCount(), 1);
}

// ------------------------------------------------------- Invalid / failed runs

TEST(BenchmarkRunnerFailures, ForcedFailureIsFailedWithNoResult) {
    BenchmarkRunner runner;
    BenchmarkRunner::Config c = QuickConfig();
    c.forceFailure = true;
    runner.Start(FastProfile(), c);
    ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));

    EXPECT_EQ(runner.GetState(), BenchmarkState::Failed);
    EXPECT_EQ(runner.ResultComputeCount(), 1);
    ExpectNotAvailable(runner.LatestResult());

    // The runner is still usable afterwards.
    runner.Start(FastProfile(), QuickConfig());
    ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));
    EXPECT_EQ(runner.GetState(), BenchmarkState::Completed);
    ExpectValidStatistics(runner.LatestResult());
}

TEST(BenchmarkRunnerFailures, ZeroMeasuredIterationsIsNotACompletedRun) {
    BenchmarkRunner runner;
    BenchmarkRunner::Config c = QuickConfig();
    c.benchmarkIterations = 0; // warm-up only: nothing is ever measured
    runner.Start(FastProfile(), c);
    ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));

    EXPECT_EQ(runner.GetState(), BenchmarkState::Failed);
    EXPECT_EQ(runner.ResultComputeCount(), 1);
    ExpectNotAvailable(runner.LatestResult());
}

TEST(BenchmarkRunnerFailures, ZeroFramesPerIterationIsNotACompletedRun) {
    BenchmarkRunner runner;
    BenchmarkRunner::Config c = QuickConfig();
    c.framesPerIteration = 0;
    runner.Start(FastProfile(), c);
    ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));

    EXPECT_EQ(runner.GetState(), BenchmarkState::Failed);
    ExpectNotAvailable(runner.LatestResult());
}

TEST(BenchmarkRunnerFailures, NegativeConfigurationIsHandledSafely) {
    BenchmarkRunner runner;
    BenchmarkRunner::Config c = QuickConfig();
    c.warmupIterations = -3;
    c.benchmarkIterations = -3;
    c.framesPerIteration = -1;
    runner.Start(FastProfile(), c);
    ASSERT_TRUE(WaitUntil([&] { return !runner.IsRunning(); }));

    EXPECT_EQ(runner.GetState(), BenchmarkState::Failed);
    ExpectNotAvailable(runner.LatestResult());
}
