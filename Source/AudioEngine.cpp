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
    for (int i = 0; i < bandCount; ++i)
        bandGains[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);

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

    updateFilterCoefficients();
    coefficientsDirty.store(false, std::memory_order_release);

    fftWritePosition = 0;
    fftData.fill(0.0f);
    fftWork.fill(0.0f);
}

void RoyalAudioEngine::audioDeviceStopped()
{
    for (auto& channel : filters)
        for (auto& filter : channel)
            filter.reset();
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

void RoyalAudioEngine::updateFilterCoefficients() noexcept
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    constexpr float q = 1.41f; // ~1/3 octave graphic EQ feel without excessive ripple

    for (int i = 0; i < bandCount; ++i)
    {
        const double freq = juce::jlimit(
            10.0, sr * 0.45, static_cast<double>(kBandFrequencies[static_cast<size_t>(i)]));
        const float gainDb = bandGains[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        const float gainLin = juce::Decibels::decibelsToGain(gainDb);

        // Non-allocating stack coefficients (safe on the real-time audio thread)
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
    }
}

void RoyalAudioEngine::getSpectrum(std::array<float, spectrumBins>& destination) const noexcept
{
    for (size_t i = 0; i < destination.size(); ++i)
        destination[i] = spectrum[i].load(std::memory_order_relaxed);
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

    const bool bypassed = bypass.load(std::memory_order_relaxed);
    const float masterGain = juce::Decibels::decibelsToGain(
        masterGainDb.load(std::memory_order_relaxed));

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
            }

            juce::FloatVectorOperations::multiply(out, masterGain, numSamples);

            // Soft clipping / safety limiter to protect ears & hardware
            for (int n = 0; n < numSamples; ++n)
            {
                const float s = out[n];
                out[n] = std::isfinite(s) ? std::tanh(s) : 0.0f;
            }
        }
    }

    if (numInputChannels > 0 && inputChannelData != nullptr && inputChannelData[0] != nullptr)
    {
        for (int n = 0; n < numSamples; ++n)
            pushSpectrumSample(inputChannelData[0][n]);
    }
}
