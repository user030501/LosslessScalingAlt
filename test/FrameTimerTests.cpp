#include <gtest/gtest.h>
#include "perf/FrameTimer.h"
#include <cmath>
#include <limits>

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
    // 2 slow frames at 0.05s (20 FPS) -> constitute 1% of 202 samples
    ft.RecordFrame(0.05);
    ft.RecordFrame(0.05);
    // 99th percentile (index floor(0.99*(202-1)) = 199) should be a 0.05s frame
    EXPECT_NEAR(ft.Low1PercentFps(), 20.0, 1e-6);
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
