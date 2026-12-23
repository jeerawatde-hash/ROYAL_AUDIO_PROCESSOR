#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>

class RoyalAudioEngine final : public juce::AudioIODeviceCallback
{
public:
    static constexpr int bandCount = 31;
    static constexpr int spectrumBins = 512;

    RoyalAudioEngine();

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(
        const float* const* inputChannelData,
        int numInputChannels,
        float* const* outputChannelData,
        int numOutputChannels,
        int numSamples,
        const juce::AudioIODeviceCallbackContext& context) override;

    void setBandGain(int band, float gainDb) noexcept;
    float getBandGain(int band) const noexcept;
    void resetAllBands() noexcept;

    void setMasterGain(float gainDb) noexcept;
    float getMasterGain() const noexcept;

    void setBypass(bool shouldBypass) noexcept;
    bool isBypassed() const noexcept;

    void getSpectrum(std::array<float, spectrumBins>& destination) const noexcept;
    static const std::array<float, bandCount>& getFrequencies() noexcept;

private:
    static constexpr int fftOrder = 10;
    static constexpr int fftSize = 1 << fftOrder;

    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window {
        fftSize, juce::dsp::WindowingFunction<float>::hann, false
    };

    std::array<float, fftSize * 2> fftData {};
    std::array<float, fftSize * 2> fftWork {};
    std::array<std::atomic<float>, spectrumBins> spectrum {};

    std::atomic<bool> coefficientsDirty { true };
    std::atomic<float> masterGainDb { 0.0f };
    std::atomic<bool> bypass { false };
    std::array<std::atomic<float>, bandCount> bandGains {};

    std::array<std::array<juce::dsp::IIR::Filter<float>, bandCount>, 2> filters;
    double sampleRate = 48000.0;
    int fftWritePosition = 0;

    void updateFilterCoefficients() noexcept;
    void pushSpectrumSample(float sample) noexcept;
};
