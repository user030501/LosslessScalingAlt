#include <gtest/gtest.h>
#include "perf/FrameTimer.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>
#include <vector>

using namespace lsalt;

TEST(FrameTimerAverageFps, Constant60Fps) {
    FrameTimer ft(10);
    // 60 FPS => 1/60 seconds per frame ~0.0166667
    for (int i = 0; i < 10; ++i) ft.RecordFrame(1.0 / 60.0);
    EXPECT_NEAR(ft.AvgFps(), 60.0, 1e-6);
    EXPECT_NEAR(ft.MinFps(), 60.0, 1e-6);
    EXPECT_NEAR(ft.MaxFps(), 60.0, 1e-6);
}

TEST(FrameTimerAverageFps, Constant30Fps) {
    FrameTimer ft(10);
    for (int i = 0; i < 10; ++i) ft.RecordFrame(1.0 / 30.0);
    EXPECT_NEAR(ft.AvgFps(), 30.0, 1e-6);
}

TEST(FrameTimerAverageFps, MixedIntervals) {
    FrameTimer ft(10);
    ft.RecordFrame(0.010); // 100 FPS
    ft.RecordFrame(0.030); // 33.33 FPS
    // Expected average FPS = 2 / (0.010+0.030) = 2 / 0.040 = 50
    EXPECT_NEAR(ft.AvgFps(), 50.0, 1e-6);
}

TEST(FrameTimerLow1PercentFps, LargeSampleSet) {
    FrameTimer ft(250);
    // 200 fast frames at 16.6667 ms (60 FPS)
    for (int i = 0; i < 200; ++i) ft.RecordFrame(1.0 / 60.0);
    // 3 slow frames at 0.05s (20 FPS): 3 of 203 samples = 1.48 %, i.e. more than 1 %.
    ft.RecordFrame(0.05);
    ft.RecordFrame(0.05);
    ft.RecordFrame(0.05);
    // Nearest rank: k = ceil(0.99 * 203) = 201, and sorted positions 201..203 are the slow frames.
    EXPECT_NEAR(ft.Low1PercentFps(), 20.0, 1e-6);
}

TEST(FrameTimerLow1PercentFps, SlowFramesBelowOnePercentAreNotTheOnePercentLow) {
    FrameTimer ft(250);
    for (int i = 0; i < 200; ++i) ft.RecordFrame(1.0 / 60.0);
    // 2 slow frames of 202 samples = 0.99 %, which is NOT more than 1 %. The original
    // version of LargeSampleSet expected 20 FPS here, but k = ceil(0.99 * 202) = 200 is
    // still a fast frame (positions 201 and 202 are the slow ones).
    ft.RecordFrame(0.05);
    ft.RecordFrame(0.05);
    EXPECT_NEAR(ft.Low1PercentFps(), 60.0, 1e-6);
    EXPECT_NEAR(ft.MinFps(), 20.0, 1e-6); // the slow frames are still the slowest
}

TEST(FrameTimerLow1PercentFps, SmallSampleCount) {
    FrameTimer ft(10);
    ft.RecordFrame(0.016); // ~62.5 FPS
    ft.RecordFrame(0.020); // 50 FPS
    ft.RecordFrame(0.018); // ~55.56 FPS
    // With only 3 samples, the 99th percentile falls on the max duration (0.020)
    EXPECT_NEAR(ft.Low1PercentFps(), 1.0 / 0.020, 1e-6);
}

TEST(FrameTimerMinMaxFps, VariedDurations) {
    FrameTimer ft(10);
    ft.RecordFrame(0.01); // 100 FPS (fastest)
    ft.RecordFrame(0.02); // 50 FPS
    ft.RecordFrame(0.05); // 20 FPS (slowest)
    EXPECT_NEAR(ft.MaxFps(), 100.0, 1e-6);
    EXPECT_NEAR(ft.MinFps(), 20.0, 1e-6);
}

TEST(FrameTimerBufferBehavior, Overflow) {
    FrameTimer ft(5); // capacity 5
    ft.RecordFrame(0.01);
    ft.RecordFrame(0.02);
    ft.RecordFrame(0.03);
    ft.RecordFrame(0.04);
    ft.RecordFrame(0.05);
    // buffer full, count should be 5
    EXPECT_EQ(ft.SampleCount(), 5u);
    // add two more, oldest values should be overwritten
    ft.RecordFrame(0.06);
    ft.RecordFrame(0.07);
    EXPECT_EQ(ft.SampleCount(), 5u);
    // after overflow the sum should reflect last 5 values (0.03,0.04,0.05,0.06,0.07)
    double expectedAvg = 5.0 / (0.03 + 0.04 + 0.05 + 0.06 + 0.07);
    EXPECT_NEAR(ft.AvgFps(), expectedAvg, 1e-6);
}

TEST(FrameTimerInvalidValues, Ignored) {
    FrameTimer ft(10);
    ft.RecordFrame(0.016);
    size_t countBefore = ft.SampleCount();
    double avgBefore = ft.AvgFps();
    double lastBefore = ft.LastFrameMs();
    // invalid inputs
    ft.RecordFrame(0.0);
    ft.RecordFrame(-0.01);
    ft.RecordFrame(std::numeric_limits<double>::quiet_NaN());
    ft.RecordFrame(std::numeric_limits<double>::infinity());
    ft.RecordFrame(-std::numeric_limits<double>::infinity());
    EXPECT_EQ(ft.SampleCount(), countBefore);
    EXPECT_NEAR(ft.AvgFps(), avgBefore, 1e-9);
    EXPECT_NEAR(ft.LastFrameMs(), lastBefore, 1e-9);
}

TEST(FrameTimerStability, RepeatedReads) {
    FrameTimer ft(10);
    ft.RecordFrame(0.016);
    ft.RecordFrame(0.016);
    double avg1 = ft.AvgFps();
    double low1 = ft.Low1PercentFps();
    double min1 = ft.MinFps();
    double max1 = ft.MaxFps();
    // no new frames added
    EXPECT_NEAR(ft.AvgFps(), avg1, 1e-9);
    EXPECT_NEAR(ft.Low1PercentFps(), low1, 1e-9);
    EXPECT_NEAR(ft.MinFps(), min1, 1e-9);
    EXPECT_NEAR(ft.MaxFps(), max1, 1e-9);
}

// ---------------------------------------------------------------------------
// 1 % low = 1 / (99th-percentile frame time), nearest rank: sorted position
// k = ceil(0.99 * n), 1-based. Frame times below are whole milliseconds so the
// expected FPS is exactly 1000 / ms.
// ---------------------------------------------------------------------------
namespace {

std::vector<int> Ramp(int n) { // 1, 2, ..., n milliseconds
    std::vector<int> v(static_cast<size_t>(n));
    std::iota(v.begin(), v.end(), 1);
    return v;
}

double Low1Percent(const std::vector<int>& ms, size_t capacity) {
    FrameTimer ft(capacity);
    for (int v : ms) ft.RecordFrame(v / 1000.0);
    return ft.Low1PercentFps();
}

// The definition itself, with no index formula: the smallest recorded value that has
// at least 99 % of the samples at or below it.
int ReferenceP99Ms(const std::vector<int>& ms) {
    std::vector<int> sorted = ms;
    std::sort(sorted.begin(), sorted.end());
    size_t atOrBelow = 0;
    while (atOrBelow < sorted.size()) {
        const int v = sorted[atOrBelow];
        while (atOrBelow < sorted.size() && sorted[atOrBelow] == v) ++atOrBelow; // now counts every sample <= v
        if (atOrBelow * 100 >= 99 * sorted.size()) return v;
    }
    return sorted.back();
}

} // namespace

TEST(FrameTimerLow1PercentFps, NoSamplesIsNotAvailable) {
    FrameTimer ft(10);
    EXPECT_EQ(ft.Low1PercentFps(), -1.0);
    EXPECT_EQ(ft.MinFps(), -1.0);
    EXPECT_EQ(ft.MaxFps(), -1.0);
    EXPECT_EQ(ft.AvgFps(), -1.0);
}

TEST(FrameTimerLow1PercentFps, OneSampleIsItsOwnOnePercentLow) {
    EXPECT_NEAR(Low1Percent({25}, 10), 1000.0 / 25, 1e-9); // k = ceil(0.99) = 1
}

TEST(FrameTimerLow1PercentFps, TwoSamplesUseTheSlowestFrame) {
    // k = ceil(1.98) = 2. The 1 % low must never be faster than the average (66.7 FPS here).
    EXPECT_NEAR(Low1Percent({10, 50}, 10), 20.0, 1e-9);
}

TEST(FrameTimerLow1PercentFps, NinetyNineSamplesStillUseTheSlowestFrame) {
    EXPECT_NEAR(Low1Percent(Ramp(99), 99), 1000.0 / 99, 1e-9); // k = ceil(98.01) = 99
}

TEST(FrameTimerLow1PercentFps, ExactlyOneHundredSamplesExcludeOnlyTheSlowestFrame) {
    EXPECT_NEAR(Low1Percent(Ramp(100), 100), 1000.0 / 99, 1e-9); // k = ceil(99.0) = 99
}

TEST(FrameTimerLow1PercentFps, OneHundredAndOneSamples) {
    EXPECT_NEAR(Low1Percent(Ramp(101), 101), 1000.0 / 100, 1e-9); // k = ceil(99.99) = 100
}

TEST(FrameTimerLow1PercentFps, ExactlyTwoHundredSamples) {
    EXPECT_NEAR(Low1Percent(Ramp(200), 200), 1000.0 / 198, 1e-9); // k = ceil(198.0) = 198
}

TEST(FrameTimerLow1PercentFps, SingleSlowFrameOfTwoHundredIsIgnored) {
    std::vector<int> ms(199, 16);
    ms.push_back(100); // 0.5 % of the samples: below the 1 % that defines the low
    EXPECT_NEAR(Low1Percent(ms, 200), 1000.0 / 16, 1e-9);
}

TEST(FrameTimerLow1PercentFps, ExactlyOnePercentSlowFramesAreStillIgnored) {
    std::vector<int> ms(99, 16);
    ms.push_back(100); // exactly 1 of 100: 99 % of the samples are <= 16 ms
    EXPECT_NEAR(Low1Percent(ms, 100), 1000.0 / 16, 1e-9);
}

TEST(FrameTimerLow1PercentFps, MoreThanOnePercentSlowFramesSetTheLow) {
    std::vector<int> ms(98, 16);
    ms.push_back(100);
    ms.push_back(100); // 2 of 100
    EXPECT_NEAR(Low1Percent(ms, 100), 1000.0 / 100, 1e-9);
}

TEST(FrameTimerLow1PercentFps, LargeSampleSetsMatchTheDefinitionAtEverySize) {
    std::mt19937 rng(12345);
    for (int n = 1; n <= 1500; ++n) {
        SCOPED_TRACE(n);
        std::vector<int> distinct = Ramp(n);
        std::shuffle(distinct.begin(), distinct.end(), rng);
        std::vector<int> repeated(static_cast<size_t>(n)); // many duplicate frame times
        for (int i = 0; i < n; ++i) repeated[static_cast<size_t>(i)] = (i * 7) % 23 + 1;

        for (const std::vector<int>* ms : {&distinct, &repeated}) {
            FrameTimer ft(static_cast<size_t>(n));
            for (int v : *ms) ft.RecordFrame(v / 1000.0);
            const double low = ft.Low1PercentFps();
            EXPECT_NEAR(low, 1000.0 / ReferenceP99Ms(*ms), 1e-6);
            EXPECT_LE(ft.MinFps(), low + 1e-9); // the low sits between the slowest and fastest frame
            EXPECT_LE(low, ft.MaxFps() + 1e-9);
        }
    }
}

TEST(FrameTimerLow1PercentFps, DoesNotDependOnRecordingOrder) {
    std::vector<int> ascending = Ramp(150);
    std::vector<int> descending(ascending.rbegin(), ascending.rend());
    std::vector<int> shuffled = ascending;
    std::mt19937 rng(7);
    std::shuffle(shuffled.begin(), shuffled.end(), rng);
    const double expected = Low1Percent(ascending, 150);
    EXPECT_DOUBLE_EQ(Low1Percent(descending, 150), expected);
    EXPECT_DOUBLE_EQ(Low1Percent(shuffled, 150), expected);
}

TEST(FrameTimerLow1PercentFps, UsesOnlyTheLatestSamplesAfterTheBufferWraps) {
    FrameTimer ft(100);
    for (int v : Ramp(150)) ft.RecordFrame(v / 1000.0); // keeps 51..150 ms
    EXPECT_EQ(ft.SampleCount(), 100u);
    EXPECT_NEAR(ft.Low1PercentFps(), 1000.0 / 149, 1e-9); // k = 99 -> 51 + 98 = 149 ms
    EXPECT_NEAR(ft.MinFps(), 1000.0 / 150, 1e-9);
    EXPECT_NEAR(ft.MaxFps(), 1000.0 / 51, 1e-9);
}

TEST(FrameTimerLow1PercentFps, InvalidSamplesDoNotChangeThePercentile) {
    FrameTimer ft(10);
    ft.RecordFrame(0.010);
    ft.RecordFrame(0.020);
    ft.RecordFrame(0.030);
    const double before = ft.Low1PercentFps();
    ft.RecordFrame(0.0);
    ft.RecordFrame(-0.01);
    ft.RecordFrame(std::numeric_limits<double>::quiet_NaN());
    ft.RecordFrame(std::numeric_limits<double>::infinity());
    EXPECT_EQ(ft.SampleCount(), 3u);
    EXPECT_DOUBLE_EQ(ft.Low1PercentFps(), before);
    EXPECT_NEAR(before, 1.0 / 0.030, 1e-9);
}
