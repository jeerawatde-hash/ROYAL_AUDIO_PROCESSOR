#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"

class MainComponent final : public juce::Component,
                            private juce::Timer,
                            private juce::Slider::Listener,
                            private juce::Button::Listener
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void sliderValueChanged(juce::Slider*) override;
    void buttonClicked(juce::Button*) override;
    void showAudioSettings();
    void updateStatusText();

    static juce::String formatFrequency(float hz);

    juce::AudioDeviceManager deviceManager;
    RoyalAudioEngine engine;

    juce::Label title;
    juce::Label status;
    juce::Label masterLabel;
    juce::Label eqTitle;
    juce::Label spectrumTitle;

    juce::TextButton deviceButton { "AUDIO DEVICES" };
    juce::TextButton feedbackButton { "FEEDBACK: ON" };
    juce::TextButton clearNotchButton { "CLR NOTCH" };
    juce::TextButton limiterButton { "LIMITER: ON" };
    juce::TextButton flatButton { "FLAT (0 dB)" };
    juce::TextButton bypassButton { "BYPASS: OFF" };

    juce::Slider masterGain;
    std::array<juce::Slider, RoyalAudioEngine::bandCount> bands;
    std::array<juce::Label, RoyalAudioEngine::bandCount> bandLabels;
    std::array<float, RoyalAudioEngine::spectrumBins> spectrumData {};

    juce::String lastStartupError;
    bool feedbackEnabled = true;
    bool limiterEnabled = true;
    bool bypassEnabled = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
