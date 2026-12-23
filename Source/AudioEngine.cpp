#include "AudioEngine.h"
#include <algorithm>
#include <cmath>

namespace
{
const std::array<float, RoyalAudioEngine::bandCount> kBandFrequencies = {
    20.0f, 25.0f, 31.5f, 40.0f, 50.0f, 63.0f, 80.0f, 100.0f,
    125.0f, 160.0f, 200.0f, 250.0f, 315.0f, 400.0f, 500.0f, 630.0f,
    800.0f, 1000.0f, 1250.0f, 1600.0f, 2000.0f, 2500.0f, 3150.0f, 4000.0f,
    5000.0f, 6300.0f, 8000.0f, 10000.0f, 12500.0f, 16000.0f, 20000.0f
};
} // namespace

RoyalAudioEngine::RoyalAudioEngine()
{
    for (auto& g : bandGains)
        g.store(0.0f, std::memory_order_relaxed);

    for (auto& bin : spectrum)
        bin.store(0.0f, std::memory_order_relaxed);
}

const std::array<float, RoyalAudioEngine::bandCount>& RoyalAudioEngine::getFrequencies() noexcept
{
    return kBandFrequencies;
}

void RoyalAudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    sampleRate = (device != nullptr && device->getCurrentSampleRate() > 0.0)
                     ? device->getCurrentSampleRate()
                     : 48000.0;

    const auto blockSize = static_cast<juce::uint32>(
        device != nullptr ? juce::jmax(1, device->getCurrentBufferSizeSamples()) : 512);

    const juce::dsp::ProcessSpec spec { sampleRate, blockSize, 1 };

    for (auto& channel : filters)
    {
        for (auto& filter : channel)
        {
            filter.reset();
            filter.prepare(spec);
        }
    }

    for (auto& channel : notchFilters)
    {
        for (auto& filter : channel)
        {
            filter.reset();
            filter.prepare(spec);
        }
    }

    updateFilterCoefficients();
    coefficientsDirty.store(false, std::memory_order_release);

    clearNotchesOnAudioThread();
    clearNotchesRequested.store(false, std::memory_order_release);

    limiterGain.fill(1.0f);
    limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);

    fftWritePosition = 0;
    fftData.fill(0.0f);
    fftWork.fill(0.0f);
    analysisFrameCounter = 0;
}

void RoyalAudioEngine::audioDeviceStopped()
{
    for (auto& channel : filters)
        for (auto& filter : channel)
            filter.reset();

    for (auto& channel : notchFilters)
        for (auto& filter : channel)
            filter.reset();

    limiterGain.fill(1.0f);
    limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);
}

void RoyalAudioEngine::setBandGain(int band, float gainDb) noexcept
{
    if (band < 0 || band >= bandCount)
        return;

    bandGains[static_cast<size_t>(band)].store(
        juce::jlimit(-12.0f, 12.0f, gainDb), std::memory_order_relaxed);
    coefficientsDirty.store(true, std::memory_order_release);
}

float RoyalAudioEngine::getBandGain(int band) const noexcept
{
    if (band < 0 || band >= bandCount)
        return 0.0f;

    return bandGains[static_cast<size_t>(band)].load(std::memory_order_relaxed);
}

void RoyalAudioEngine::resetAllBands() noexcept
{
    for (auto& g : bandGains)
        g.store(0.0f, std::memory_order_relaxed);

    coefficientsDirty.store(true, std::memory_order_release);
}

void RoyalAudioEngine::setMasterGain(float gainDb) noexcept
{
    masterGainDb.store(juce::jlimit(-24.0f, 12.0f, gainDb), std::memory_order_relaxed);
}

float RoyalAudioEngine::getMasterGain() const noexcept
{
    return masterGainDb.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setBypass(bool shouldBypass) noexcept
{
    bypass.store(shouldBypass, std::memory_order_relaxed);
}

bool RoyalAudioEngine::isBypassed() const noexcept
{
    return bypass.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setFeedbackProtection(bool enabled) noexcept
{
    feedbackProtection.store(enabled, std::memory_order_relaxed);
}

bool RoyalAudioEngine::isFeedbackProtectionEnabled() const noexcept
{
    return feedbackProtection.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::resetFeedbackNotches() noexcept
{
    clearNotchesRequested.store(true, std::memory_order_release);
}

int RoyalAudioEngine::getActiveFeedbackNotchCount() const noexcept
{
    return activeNotchCount.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setLimiterEnabled(bool enabled) noexcept
{
    limiterEnabled.store(enabled, std::memory_order_relaxed);
    if (!enabled)
        limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);
}

bool RoyalAudioEngine::isLimiterEnabled() const noexcept
{
    return limiterEnabled.load(std::memory_order_relaxed);
}

float RoyalAudioEngine::getLimiterGainReductionDb() const noexcept
{
    return limiterGainReductionDb.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::clearNotchesOnAudioThread() noexcept
{
    for (auto& channel : notchFilters)
        for (auto& filter : channel)
            filter.reset();

    notchActive.fill(false);
    notchFrequencies.fill(0.0f);
    notchAge.fill(0);
    candidateBin = -1;
    candidatePersistence = 0;
    activeNotchCount.store(0, std::memory_order_relaxed);
}

void RoyalAudioEngine::updateFilterCoefficients() noexcept
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    constexpr float q = 1.41f;

    for (int i = 0; i < bandCount; ++i)
    {
        const double freq = juce::jlimit(
            10.0, sr * 0.45, static_cast<double>(kBandFrequencies[static_cast<size_t>(i)]));
        const float gainDb = bandGains[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        const float gainLin = juce::Decibels::decibelsToGain(gainDb);

        const auto coeffs = juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter(
            sr, static_cast<float>(freq), q, gainLin);

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& filter = filters[static_cast<size_t>(ch)][static_cast<size_t>(i)];
            if (filter.coefficients != nullptr)
                *filter.coefficients = coeffs;
        }
    }
}

void RoyalAudioEngine::installFeedbackNotch(float frequency) noexcept
{
    int slot = -1;
    for (int i = 0; i < maxFeedbackNotches; ++i)
    {
        if (!notchActive[static_cast<size_t>(i)])
        {
            slot = i;
            break;
        }
    }

    // Replace the oldest notch when all slots are occupied.
    if (slot < 0)
    {
        slot = 0;
        for (int i = 1; i < maxFeedbackNotches; ++i)
        {
            if (notchAge[static_cast<size_t>(i)] < notchAge[static_cast<size_t>(slot)])
                slot = i;
        }
    }

    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const float safeFrequency = juce::jlimit(180.0f, static_cast<float>(sr * 0.40), frequency);

    // Non-allocating JUCE 8 API: ArrayCoefficients::makeNotch (NOT makeNotchFilter)
    const auto coeffs = juce::dsp::IIR::ArrayCoefficients<float>::makeNotch(
        sr, safeFrequency, 18.0f);

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& filter = notchFilters[static_cast<size_t>(ch)][static_cast<size_t>(slot)];
        if (filter.coefficients != nullptr)
            *filter.coefficients = coeffs;
        filter.reset();
    }

    notchActive[static_cast<size_t>(slot)] = true;
    notchFrequencies[static_cast<size_t>(slot)] = safeFrequency;
    notchAge[static_cast<size_t>(slot)] = analysisFrameCounter;

    int count = 0;
    for (bool active : notchActive)
        if (active)
            ++count;

    activeNotchCount.store(count, std::memory_order_relaxed);
}

void RoyalAudioEngine::analyseFeedbackSpectrum(const float* rawMagnitudes) noexcept
{
    if (!feedbackProtection.load(std::memory_order_relaxed))
        return;

    const float normFactor = 1.0f / static_cast<float>(fftSize / 2);
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;

    // Focus on ~180 Hz to ~5 kHz where feedback howling typically occurs.
    const float hzPerBin = static_cast<float>(sr) / static_cast<float>(fftSize);
    const int firstBin = juce::jlimit(2, spectrumBins - 2, static_cast<int>(std::ceil(180.0f / hzPerBin)));
    const int lastBin = juce::jlimit(firstBin + 1, spectrumBins - 2, static_cast<int>(std::floor(5500.0f / hzPerBin)));

    int peakBin = -1;
    float peak = 0.0f;
    for (int bin = firstBin; bin <= lastBin; ++bin)
    {
        const float value = rawMagnitudes[bin] * normFactor;
        if (value > peak)
        {
            peak = value;
            peakBin = bin;
        }
    }

    // Normalized threshold (~ -30 dBFS) avoids triggering on quiet room noise.
    if (peakBin < 0 || peak < 0.03f)
    {
        candidateBin = -1;
        candidatePersistence = 0;
        return;
    }

    float neighbourSum = 0.0f;
    int neighbourCount = 0;
    for (int offset = -5; offset <= 5; ++offset)
    {
        if (offset >= -1 && offset <= 1)
            continue;

        const int bin = peakBin + offset;
        if (bin >= firstBin && bin <= lastBin)
        {
            neighbourSum += rawMagnitudes[bin] * normFactor;
            ++neighbourCount;
        }
    }

    const float neighbourAverage = neighbourCount > 0
                                       ? neighbourSum / static_cast<float>(neighbourCount)
                                       : 0.0f;
    const bool narrowPeak = peak > juce::jmax(0.005f, neighbourAverage * 9.0f);

    if (!narrowPeak)
    {
        candidateBin = -1;
        candidatePersistence = 0;
        return;
    }

    if (candidateBin >= 0 && std::abs(candidateBin - peakBin) <= 2)
        ++candidatePersistence;
    else
    {
        candidateBin = peakBin;
        candidatePersistence = 1;
    }

    // Require a sustained narrow peak over 8 FFT frames (~170 ms @ 48 kHz).
    if (candidatePersistence >= 8)
    {
        const float frequency = static_cast<float>(candidateBin) * hzPerBin;
        bool alreadyCovered = false;
        for (int i = 0; i < maxFeedbackNotches; ++i)
        {
            if (notchActive[static_cast<size_t>(i)] &&
                std::abs(notchFrequencies[static_cast<size_t>(i)] - frequency) < 100.0f)
            {
                alreadyCovered = true;
                break;
            }
        }

        if (!alreadyCovered)
            installFeedbackNotch(frequency);

        candidatePersistence = 0;
        candidateBin = -1;
    }
}

void RoyalAudioEngine::pushSpectrumSample(float sample) noexcept
{
    fftData[static_cast<size_t>(fftWritePosition)] = sample;
    if (++fftWritePosition >= fftSize)
    {
        fftWritePosition = 0;
        std::copy(fftData.begin(), fftData.end(), fftWork.begin());
        window.multiplyWithWindowingTable(fftWork.data(), fftSize);
        fft.performFrequencyOnlyForwardTransform(fftWork.data());

        constexpr float minDb = -72.0f;
        constexpr float maxDb = 0.0f;
        const float normFactor = 1.0f / static_cast<float>(fftSize / 2);

        for (int i = 0; i < spectrumBins; ++i)
        {
            const float mag = fftWork[static_cast<size_t>(i)] * normFactor;
            const float db = juce::Decibels::gainToDecibels(mag, minDb);
            const float normalized = juce::jlimit(0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
            spectrum[static_cast<size_t>(i)].store(normalized, std::memory_order_relaxed);
        }

        ++analysisFrameCounter;
        analyseFeedbackSpectrum(fftWork.data());
    }
}

void RoyalAudioEngine::getSpectrum(std::array<float, spectrumBins>& destination) const noexcept
{
    for (size_t i = 0; i < destination.size(); ++i)
        destination[i] = spectrum[i].load(std::memory_order_relaxed);
}

float RoyalAudioEngine::processLimiter(float* samples, int numSamples, int channel) noexcept
{
    if (samples == nullptr || channel < 0 || channel >= 2)
        return 1.0f;

    if (!limiterEnabled.load(std::memory_order_relaxed))
        return 1.0f;

    constexpr float ceiling = 0.89125094f; // -1.0 dBFS
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const float release = static_cast<float>(std::exp(-1.0 / (0.050 * sr)));

    float gain = limiterGain[static_cast<size_t>(channel)];
    float minGain = 1.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float s = std::isfinite(samples[i]) ? samples[i] : 0.0f;
        const float magnitude = std::abs(s);
        const float requiredGain = magnitude > ceiling ? ceiling / magnitude : 1.0f;

        if (requiredGain < gain)
            gain = requiredGain; // immediate attack
        else
            gain = 1.0f - (1.0f - gain) * release; // ~50 ms release

        if (gain < minGain)
            minGain = gain;

        samples[i] = juce::jlimit(-ceiling, ceiling, s * gain);
    }

    limiterGain[static_cast<size_t>(channel)] = gain;
    return minGain;
}

void RoyalAudioEngine::audioDeviceIOCallbackWithContext(
    const float* const* inputChannelData,
    int numInputChannels,
    float* const* outputChannelData,
    int numOutputChannels,
    int numSamples,
    const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;

    if (numSamples <= 0 || outputChannelData == nullptr)
        return;

    if (coefficientsDirty.exchange(false, std::memory_order_acquire))
        updateFilterCoefficients();

    if (clearNotchesRequested.exchange(false, std::memory_order_acquire))
        clearNotchesOnAudioThread();

    const bool bypassed = bypass.load(std::memory_order_relaxed);
    const bool fbEnabled = feedbackProtection.load(std::memory_order_relaxed);
    const float masterGain = juce::Decibels::decibelsToGain(
        masterGainDb.load(std::memory_order_relaxed));

    float blockMinLimiterGain = 1.0f;

    for (int ch = 0; ch < numOutputChannels; ++ch)
    {
        float* out = outputChannelData[ch];
        if (out == nullptr)
            continue;

        const int inCh = (numInputChannels > 0) ? juce::jmin(ch, numInputChannels - 1) : -1;
        const float* in = (inCh >= 0 && inputChannelData != nullptr) ? inputChannelData[inCh] : nullptr;

        if (in == nullptr)
        {
            juce::FloatVectorOperations::clear(out, numSamples);
            continue;
        }

        juce::FloatVectorOperations::copy(out, in, numSamples);

        if (!bypassed)
        {
            if (ch < 2)
            {
                juce::dsp::AudioBlock<float> block(&out, 1, static_cast<size_t>(numSamples));
                juce::dsp::ProcessContextReplacing<float> ctx(block);

                for (int b = 0; b < bandCount; ++b)
                    filters[static_cast<size_t>(ch)][static_cast<size_t>(b)].process(ctx);

                if (fbEnabled)
                {
                    for (int n = 0; n < maxFeedbackNotches; ++n)
                    {
                        if (notchActive[static_cast<size_t>(n)])
                            notchFilters[static_cast<size_t>(ch)][static_cast<size_t>(n)].process(ctx);
                    }
                }
            }

            juce::FloatVectorOperations::multiply(out, masterGain, numSamples);
        }

        const float chMinGain = processLimiter(out, numSamples, ch);
        if (chMinGain < blockMinLimiterGain)
            blockMinLimiterGain = chMinGain;
    }

    if (limiterEnabled.load(std::memory_order_relaxed))
    {
        const float grDb = blockMinLimiterGain < 0.9999f
                               ? juce::Decibels::gainToDecibels(blockMinLimiterGain, -60.0f)
                               : 0.0f;
        limiterGainReductionDb.store(grDb, std::memory_order_relaxed);
    }

    if (numInputChannels > 0 && inputChannelData != nullptr && inputChannelData[0] != nullptr)
    {
        for (int n = 0; n < numSamples; ++n)
            pushSpectrumSample(inputChannelData[0][n]);
    }
}
