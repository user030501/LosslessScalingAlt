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

    // 1 % low FPS = 1 / (99th-percentile frame time), by the nearest-rank method.
    //
    // Sort the n stored frame times ascending, t(1) <= ... <= t(n). The 99th percentile is
    // t(k) with k = ceil(0.99 * n) = floor((99 * n + 99) / 100), 1-based. It is always a frame
    // time that was actually recorded: the smallest one with at least 99 % of the samples at
    // or below it. Consequences: k = n for n <= 99, so with few samples the 1 % low is simply
    // the slowest frame; the slowest frame only drops out once more than 1 % of the samples
    // are slower than the rest (n = 100 -> k = 99, n = 200 -> k = 198).
    // The result may be noisy for small n; callers may decide to treat it as N/A.
    double Low1PercentFps() const {
        if (m_count == 0) return -1.0;
        const std::vector<double> sorted = SortedSamples();
        const std::size_t rank = (99 * m_count + 99) / 100; // integer math: no rounding at boundaries
        return 1.0 / sorted[rank - 1];
    }

    // Slowest frame -> lowest FPS, fastest frame -> highest FPS.
    double MinFps() const { return m_count == 0 ? -1.0 : 1.0 / SortedSamples().back(); }
    double MaxFps() const { return m_count == 0 ? -1.0 : 1.0 / SortedSamples().front(); }

    // Last recorded frame time in milliseconds.
    double LastFrameMs() const { return m_lastSec > 0.0 ? m_lastSec * 1000.0 : -1.0; }

    // Number of samples currently stored.
    std::size_t SampleCount() const { return m_count; }

private:
    // The stored frame times (oldest to newest ring-buffer order, then sorted ascending).
    std::vector<double> SortedSamples() const {
        std::vector<double> copy(m_count);
        for (std::size_t i = 0; i < m_count; ++i) {
            std::size_t idx = (m_index + m_capacity - m_count + i) % m_capacity;
            copy[i] = m_samples[idx];
        }
        std::sort(copy.begin(), copy.end());
        return copy;
    }

    std::size_t m_capacity;
    double *m_samples;
    std::size_t m_index = 0;          // next write position
    std::size_t m_count = 0;          // number of valid samples stored
    double m_lastSec = -1.0;          // last recorded frame duration
};

} // namespace lsalt
