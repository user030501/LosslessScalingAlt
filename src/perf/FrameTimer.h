#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <vector>

namespace lsalt {

/**
 * FrameTimer records per-frame elapsed time and provides statistics such as
 * average FPS, 1 % low FPS, minimum and maximum FPS, and the last frame time.
 * It stores a circular buffer of the most recent N frame intervals (default
 * 200). Statistics are computed on demand from the current buffer contents.
 * If no frames have been recorded, getter functions return -1.0 to indicate
 * unavailable data.
 */
class FrameTimer {
public:
    explicit FrameTimer(std::size_t capacity = 200) : m_capacity(capacity), m_samples(new double[capacity]) {}
    ~FrameTimer() { delete[] m_samples; }

    // Record a frame duration in seconds (as measured by a high‑resolution steady clock).
    // Invalid values (zero, negative, NaN, infinities) are ignored.
    void RecordFrame(double seconds) {
        if (!std::isfinite(seconds) || seconds <= 0.0) return; // reject invalid measurements
        m_lastSec = seconds;
        m_samples[m_index] = seconds;
        m_index = (m_index + 1) % m_capacity;
        if (m_count < m_capacity) ++m_count;
    }

    // Average frames‑per‑second over stored samples.
    // Computed as (number of samples) / (sum of frame durations).
    double AvgFps() const {
        if (m_count == 0) return -1.0;
        double sum = 0.0;
        for (std::size_t i = 0; i < m_count; ++i) {
            std::size_t idx = (m_index + m_capacity - m_count + i) % m_capacity;
            sum += m_samples[idx];
        }
        if (sum <= 0.0) return -1.0;
        return static_cast<double>(m_count) / sum;
    }

    // 1 % low FPS (inverse of 99th percentile frame time).
    // For small sample sets (< 100) we still compute the percentile but note that
    // the result may be noisy; callers may decide to treat it as N/A.
    double Low1PercentFps() const { return ComputeFpsFromPercentile(0.99); }

    double MinFps() const { return ComputeFpsFromPercentile(0.0, true); }
    double MaxFps() const { return ComputeFpsFromPercentile(1.0, true); }

    // Last recorded frame time in milliseconds.
    double LastFrameMs() const { return m_lastSec > 0.0 ? m_lastSec * 1000.0 : -1.0; }

    // Number of samples currently stored.
    std::size_t SampleCount() const { return m_count; }

private:
    // Helper to compute FPS from a percentile of stored frame times.
    double ComputeFpsFromPercentile(double percentile, bool reverse = false) const {
        if (m_count == 0) return -1.0;
        std::vector<double> copy(m_count);
        for (std::size_t i = 0; i < m_count; ++i) {
            std::size_t idx = (m_index + m_capacity - m_count + i) % m_capacity;
            copy[i] = m_samples[idx];
        }
        std::sort(copy.begin(), copy.end());
        double frameSec;
        if (reverse) {
            // For MinFps we need the maximum frame time; for MaxFps the minimum.
            frameSec = (percentile == 0.0) ? copy.back() : copy.front();
        } else {
            // Position is floor(percentile * (n-1)). Using static_cast<size_t> truncates.
            std::size_t pos = static_cast<std::size_t>(percentile * (m_count - 1));
            frameSec = copy[pos];
        }
        return 1.0 / frameSec;
    }

    std::size_t m_capacity;
    double *m_samples;
    std::size_t m_index = 0;          // next write position
    std::size_t m_count = 0;          // number of valid samples stored
    double m_lastSec = -1.0;          // last recorded frame duration
};

} // namespace lsalt
