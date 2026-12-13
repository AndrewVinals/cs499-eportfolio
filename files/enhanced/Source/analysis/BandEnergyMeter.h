#pragma once
#include <array>
#include <cmath>
#include <cstddef>

// Milestone Three's analysis: two one-pole low-passes split each sample into three
// complementary bands. O(1) work per sample and channel; O(channels) state.
class BandEnergyMeter {
public:
    static constexpr double lowCutoffHz = 200.0, highCutoffHz = 2500.0;

    void prepare(double sampleRate) {
        constexpr double twoPi = 6.283185307179586;
        lowSmoothing  = static_cast<float>(std::exp(-twoPi * lowCutoffHz / sampleRate));
        highSmoothing = static_cast<float>(std::exp(-twoPi * highCutoffHz / sampleRate));
        lowState.fill(0.0f);
        upperState.fill(0.0f);
        beginBlock();
    }
    void beginBlock() { sums.fill(0.0f); }
    void push(size_t channel, float x) {
        float& low = lowState[channel];
        float& upper = upperState[channel];
        low   = lowSmoothing * low + (1.0f - lowSmoothing) * x;
        upper = highSmoothing * upper + (1.0f - highSmoothing) * x;
        const float mid = upper - low, high = x - upper;
        sums[0] += low * low; sums[1] += mid * mid; sums[2] += high * high;
    }
    const std::array<float, 3>& energy() const { return sums; }

private:
    std::array<float, 2> lowState {}, upperState {};
    std::array<float, 3> sums {};
    float lowSmoothing = 0.0f, highSmoothing = 0.0f;
};
