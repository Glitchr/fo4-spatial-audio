#include "test_framework.h"
#include "core/filter_svf.h"
#include "core/resampler.h"

#include <cmath>
#include <vector>

using namespace fo4_spatial;

namespace {

constexpr double kPi = 3.14159265358979323846;

float CutoffToXAudio2Freq(float cutoffHz, float sampleRate) {
    float f = 2.0f * std::sin(static_cast<float>(kPi) * cutoffHz / sampleRate);
    return (f > 1.0f) ? 1.0f : f;
}

float CutoffToOnePoleCoeff(float cutoffHz, float sampleRate) {
    return 1.0f - std::exp(-2.0f * static_cast<float>(kPi) * cutoffHz / sampleRate);
}

// Measures steady-state gain in dB of a sine wave through FilterSvf
double MeasureFilterGainDb(const FilterParams& params, double freqHz, double sampleRate = 48000.0) {
    const uint32_t totalFrames = 4800; // 100 ms
    const uint32_t skipFrames = 2400;  // measure steady state
    std::vector<float> buf(totalFrames);
    for (uint32_t i = 0; i < totalFrames; ++i) {
        buf[i] = static_cast<float>(std::sin(2.0 * kPi * freqHz * static_cast<double>(i) / sampleRate));
    }

    FilterSvf filter;
    filter.ProcessInPlace(buf.data(), totalFrames, params);

    double sumSq = 0.0;
    for (uint32_t i = skipFrames; i < totalFrames; ++i) {
        sumSq += static_cast<double>(buf[i]) * static_cast<double>(buf[i]);
    }
    double rmsOut = std::sqrt(sumSq / static_cast<double>(totalFrames - skipFrames));
    double rmsIn = std::sqrt(0.5);
    double ratio = rmsOut / rmsIn;
    if (ratio < 1e-9) {
        return -180.0;
    }
    return 20.0 * std::log10(ratio);
}

} // namespace

TEST_CASE(FilterSvf_LowPassAttenuationAndPassband) {
    FilterParams lp{};
    lp.enabled = true;
    lp.type = kFilterLowPass;
    lp.frequency = CutoffToXAudio2Freq(1000.0f, 48000.0f);
    lp.oneOverQ = 1.0f;

    double db100 = MeasureFilterGainDb(lp, 100.0);
    double db12k = MeasureFilterGainDb(lp, 12000.0);
    REQUIRE(std::fabs(db100) < 0.5);
    REQUIRE(db12k < -15.0);
}

TEST_CASE(FilterSvf_HighPassAtFrequencyOneIsNotBypassed) {
    FilterParams hp{};
    hp.enabled = true;
    hp.type = kFilterHighPass;
    hp.frequency = 1.0f; // fc = fs / 6 = 8 kHz at 48 kHz
    hp.oneOverQ = 1.0f;

    FilterSvf f;
    REQUIRE(!f.IsUnityBypass(hp));

    double db1k = MeasureFilterGainDb(hp, 1000.0);
    double db16k = MeasureFilterGainDb(hp, 16000.0);
    REQUIRE(db1k < -15.0);
    REQUIRE(db16k > -3.0);
}

TEST_CASE(FilterSvf_BandPassAndNotchResponses) {
    FilterParams bp{};
    bp.enabled = true;
    bp.type = kFilterBandPass;
    bp.frequency = CutoffToXAudio2Freq(2000.0f, 48000.0f);
    bp.oneOverQ = 1.0f;

    REQUIRE(MeasureFilterGainDb(bp, 2000.0) > -2.0);
    REQUIRE(MeasureFilterGainDb(bp, 100.0) < -15.0);
    REQUIRE(MeasureFilterGainDb(bp, 16000.0) < -10.0);

    FilterParams notch{};
    notch.enabled = true;
    notch.type = kFilterNotch;
    notch.frequency = CutoffToXAudio2Freq(2000.0f, 48000.0f);
    notch.oneOverQ = 1.0f;

    REQUIRE(MeasureFilterGainDb(notch, 2000.0) < -18.0);
    REQUIRE(std::fabs(MeasureFilterGainDb(notch, 100.0)) < 1.0);
    REQUIRE(std::fabs(MeasureFilterGainDb(notch, 16000.0)) < 1.5);
}

TEST_CASE(FilterSvf_OnePoleLowPassAndHighPass) {
    FilterSvf f;

    // type 4 (LPF 1-pole) with frequency == 1.0 is unity bypass
    FilterParams lpUnity{kFilterLowPassOnePole, 1.0f, 1.0f, true};
    REQUIRE(f.IsUnityBypass(lpUnity));

    // type 5 (HPF 1-pole) with frequency == 1.0 is NOT unity bypass
    FilterParams hpMax{kFilterHighPassOnePole, 1.0f, 1.0f, true};
    REQUIRE(!f.IsUnityBypass(hpMax));
    REQUIRE(MeasureFilterGainDb(hpMax, 1000.0) < -40.0);

    // 1-pole LPF at 1 kHz passes 100 Hz and attenuates 12 kHz
    FilterParams lp1{kFilterLowPassOnePole, CutoffToOnePoleCoeff(1000.0f, 48000.0f), 1.0f, true};
    REQUIRE(std::fabs(MeasureFilterGainDb(lp1, 100.0)) < 0.5);
    REQUIRE(MeasureFilterGainDb(lp1, 12000.0) < -15.0);

    // 1-pole HPF at 4 kHz: exact theoretical gain is ~-28 dB at 200 Hz and ~-2.66 dB at 16 kHz
    FilterParams hp1{kFilterHighPassOnePole, CutoffToOnePoleCoeff(4000.0f, 48000.0f), 1.0f, true};
    REQUIRE(MeasureFilterGainDb(hp1, 200.0) < -20.0);
    REQUIRE(MeasureFilterGainDb(hp1, 16000.0) > -3.5);
}

TEST_CASE(FilterSvf_HighQStabilityNoDivergence) {
    FilterParams hiQ{};
    hiQ.enabled = true;
    hiQ.type = kFilterLowPass;
    hiQ.frequency = 0.95f;
    hiQ.oneOverQ = 0.1f;

    std::vector<float> buf(4800);
    for (uint32_t i = 0; i < 4800; ++i) {
        // Excite near Nyquist / resonance with alternating impulses + sine
        buf[i] = (i % 2 == 0) ? 1.0f : -1.0f;
    }

    FilterSvf filter;
    REQUIRE(!filter.IsUnityBypass(hiQ));
    filter.ProcessInPlace(buf.data(), 4800, hiQ);

    bool changed = false;
    for (uint32_t i = 0; i < 4800; ++i) {
        REQUIRE(std::isfinite(buf[i]));
        REQUIRE(std::fabs(buf[i]) < 20.0f);
        float orig = (i % 2 == 0) ? 1.0f : -1.0f;
        if (std::fabs(buf[i] - orig) > 0.1f) {
            changed = true;
        }
    }
    REQUIRE(changed);
}

TEST_CASE(Resampler_FastPath48kExactCopy) {
    StatefulResampler rs;
    rs.Configure(48000, 48000);

    float in[480];
    float out[480];
    for (uint32_t i = 0; i < 480; ++i) {
        in[i] = static_cast<float>(i) * 0.001f - 0.25f;
    }

    uint32_t written = rs.Process(in, 480, out, 480);
    REQUIRE_EQ(written, 480u);
    for (uint32_t i = 0; i < 480; ++i) {
        REQUIRE_NEAR(out[i], in[i], 0.0f);
    }
}

TEST_CASE(Resampler_44100To48000CrossQuantumContinuity) {
    StatefulResampler rs;
    rs.Configure(44100, 48000);

    constexpr double freq = 440.0;
    constexpr uint32_t numQuanta = 20;
    constexpr uint32_t inChunk = 441;

    std::vector<float> allOut;
    allOut.reserve(numQuanta * 480);

    uint64_t inSampleIdx = 0;
    for (uint32_t q = 0; q < numQuanta; ++q) {
        float in[inChunk];
        for (uint32_t i = 0; i < inChunk; ++i) {
            in[i] = static_cast<float>(std::sin(2.0 * kPi * freq * static_cast<double>(inSampleIdx++) / 44100.0));
        }
        float out[600];
        uint32_t n = rs.Process(in, inChunk, out, 600);
        allOut.insert(allOut.end(), out, out + n);
    }

    REQUIRE_EQ(allOut.size(), static_cast<size_t>(numQuanta * 480));

    // Skip initial 10 samples (startup filter priming), then verify continuous 440 Hz sine
    // with zero 100 Hz quantum-boundary clicks (accounting for 2-sample resampler group delay)
    const double delayOutSamples = 2.0 * (48000.0 / 44100.0);
    double maxDiff = 0.0;
    for (size_t i = 10; i < allOut.size() - 10; ++i) {
        double expected = std::sin(2.0 * kPi * freq * (static_cast<double>(i) - delayOutSamples) / 48000.0);
        double diff = std::fabs(static_cast<double>(allOut[i]) - expected);
        if (diff > maxDiff) {
            maxDiff = diff;
        }
    }
    REQUIRE(maxDiff < 0.02);
}

TEST_CASE(Resampler_22050AlternatingQuantaTo48000Continuity) {
    StatefulResampler rs;
    rs.Configure(22050, 48000);

    constexpr double freq = 440.0;
    constexpr uint32_t numQuanta = 20;

    std::vector<float> allOut;
    allOut.reserve(numQuanta * 480);

    uint64_t inSampleIdx = 0;
    for (uint32_t q = 0; q < numQuanta; ++q) {
        const uint32_t inChunk = (q % 2 == 0) ? 220u : 221u;
        float in[221];
        for (uint32_t i = 0; i < inChunk; ++i) {
            in[i] = static_cast<float>(std::sin(2.0 * kPi * freq * static_cast<double>(inSampleIdx++) / 22050.0));
        }
        float out[600];
        uint32_t n = rs.Process(in, inChunk, out, 600);
        allOut.insert(allOut.end(), out, out + n);
    }

    REQUIRE_EQ(allOut.size(), static_cast<size_t>(numQuanta * 480));

    const double delayOutSamples = 2.0 * (48000.0 / 22050.0);
    double maxDiff = 0.0;
    for (size_t i = 16; i < allOut.size() - 16; ++i) {
        double expected = std::sin(2.0 * kPi * freq * (static_cast<double>(i) - delayOutSamples) / 48000.0);
        double diff = std::fabs(static_cast<double>(allOut[i]) - expected);
        if (diff > maxDiff) {
            maxDiff = diff;
        }
    }
    REQUIRE(maxDiff < 0.02);
}
