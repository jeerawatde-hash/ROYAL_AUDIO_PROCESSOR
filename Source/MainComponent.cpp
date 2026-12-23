#include "MainComponent.h"
#include <cmath>

MainComponent::MainComponent()
{
    setSize(1280, 820);

    const auto error = deviceManager.initialiseWithDefaultDevices(2, 2);
    deviceManager.addAudioCallback(&engine);

    title.setText("ROYAL AUDIO PROCESSOR", juce::dontSendNotification);
    title.setFont(juce::Font(juce::FontOptions(28.0f, juce::Font::bold)));
    title.setColour(juce::Label::textColourId, juce::Colour(0xfff8fafc));
    addAndMakeVisible(title);

    status.setText(error.isEmpty() ? "AUDIO ENGINE READY" : "AUDIO DEVICE: " + error,
                   juce::dontSendNotification);
    status.setColour(juce::Label::textColourId,
                     error.isEmpty() ? juce::Colour(0xff86efac) : juce::Colour(0xfffca5a5));
    addAndMakeVisible(status);

    deviceButton.addListener(this);
    flatButton.addListener(this);
    bypassButton.addListener(this);
    addAndMakeVisible(deviceButton);
    addAndMakeVisible(flatButton);
    addAndMakeVisible(bypassButton);

    masterLabel.setText("MASTER OUTPUT", juce::dontSendNotification);
    masterLabel.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible(masterLabel);

    masterGain.setSliderStyle(juce::Slider::LinearHorizontal);
    masterGain.setTextBoxStyle(juce::Slider::TextBoxRight, false, 72, 24);
    masterGain.setRange(-24.0, 12.0, 0.1);
    masterGain.setValue(0.0, juce::dontSendNotification);
    masterGain.setTextValueSuffix(" dB");
    masterGain.addListener(this);
    addAndMakeVisible(masterGain);

    eqTitle.setText("31-BAND GRAPHIC EQUALIZER  |  +/-12 dB", juce::dontSendNotification);
    eqTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(eqTitle);

    const auto& freqs = RoyalAudioEngine::getFrequencies();
    const juce::Font smallFont(juce::FontOptions(10.5f));

    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        auto& s = bands[static_cast<size_t>(i)];
        s.setSliderStyle(juce::Slider::LinearVertical);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 44, 18);
        s.setRange(-12.0, 12.0, 0.1);
        s.setValue(0.0, juce::dontSendNotification);
        s.setDoubleClickReturnValue(true, 0.0);
        s.setColour(juce::Slider::thumbColourId, juce::Colour(0xff38bdf8));
        s.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.addListener(this);
        addAndMakeVisible(s);

        auto& lbl = bandLabels[static_cast<size_t>(i)];
        lbl.setText(formatFrequency(freqs[static_cast<size_t>(i)]), juce::dontSendNotification);
        lbl.setFont(smallFont);
        lbl.setJustificationType(juce::Justification::centred);
        lbl.setColour(juce::Label::textColourId, juce::Colour(0xff94a3b8));
        addAndMakeVisible(lbl);
    }

    spectrumTitle.setText("LIVE INPUT SPECTRUM", juce::dontSendNotification);
    spectrumTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(spectrumTitle);

    startTimerHz(24);
}

MainComponent::~MainComponent()
{
    stopTimer();
    deviceManager.removeAudioCallback(&engine);
    deviceManager.closeAudioDevice();
}

juce::String MainComponent::formatFrequency(float hz)
{
    if (hz >= 1000.0f)
    {
        const float khz = hz / 1000.0f;
        const bool isWhole = std::abs(khz - std::round(khz)) < 0.05f;
        return juce::String(khz, isWhole ? 0 : 1) + "k";
    }

    const bool isWhole = std::abs(hz - std::round(hz)) < 0.05f;
    return juce::String(hz, isWhole ? 0 : 1);
}

void MainComponent::showAudioSettings()
{
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(new juce::AudioDeviceSelectorComponent(
        deviceManager, 0, 2, 0, 2, false, false, true, false));
    options.dialogTitle = "ROYAL AUDIO DEVICE SETTINGS";
    options.dialogBackgroundColour = juce::Colour(0xff111827);
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff0b1120));

    g.setColour(juce::Colour(0xff172033));
    g.fillRoundedRectangle(18.0f, 94.0f, static_cast<float>(getWidth() - 36), 478.0f, 12.0f);
    g.setColour(juce::Colour(0xff334155));
    g.drawRoundedRectangle(18.0f, 94.0f, static_cast<float>(getWidth() - 36), 478.0f, 12.0f, 1.0f);

    const float x0 = 30.0f;
    const float y0 = 610.0f;
    const float w = static_cast<float>(getWidth() - 60);
    const float hBox = static_cast<float>(juce::jmax(100, getHeight() - 640));

    g.setColour(juce::Colour(0xff172033));
    g.fillRoundedRectangle(x0, y0, w, hBox, 10.0f);
    g.setColour(juce::Colour(0xff334155));
    g.drawRoundedRectangle(x0, y0, w, hBox, 10.0f, 1.0f);

    const float barW = w / static_cast<float>(spectrumData.size());
    const float innerH = hBox - 20.0f;
    g.setColour(juce::Colour(0xff38bdf8));

    for (size_t i = 0; i < spectrumData.size(); ++i)
    {
        const float h = juce::jlimit(0.0f, innerH, spectrumData[i] * innerH);
        if (h > 0.5f)
        {
            g.fillRect(x0 + static_cast<float>(i) * barW,
                       y0 + hBox - 10.0f - h,
                       juce::jmax(1.0f, barW - 0.5f),
                       h);
        }
    }
}

void MainComponent::resized()
{
    title.setBounds(24, 16, 520, 48);
    deviceButton.setBounds(getWidth() - 375, 22, 138, 36);
    flatButton.setBounds(getWidth() - 228, 22, 105, 36);
    bypassButton.setBounds(getWidth() - 114, 22, 96, 36);
    status.setBounds(25, 68, getWidth() - 50, 22);

    masterLabel.setBounds(28, 104, 140, 24);
    masterGain.setBounds(170, 102, 340, 28);
    eqTitle.setBounds(28, 142, 500, 24);

    const int left = 24;
    const int top = 170;
    const int totalWidth = getWidth() - 48;
    const int cell = totalWidth / RoyalAudioEngine::bandCount;

    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        const int x = left + i * cell;
        const int w = juce::jmax(28, cell - 1);
        bands[static_cast<size_t>(i)].setBounds(x, top, w, 362);
        bandLabels[static_cast<size_t>(i)].setBounds(x, top + 364, w, 20);
    }

    spectrumTitle.setBounds(28, 582, 300, 22);
}

void MainComponent::timerCallback()
{
    engine.getSpectrum(spectrumData);
    repaint(24, 606, getWidth() - 48, getHeight() - 620);
}

void MainComponent::sliderValueChanged(juce::Slider* slider)
{
    if (slider == &masterGain)
    {
        engine.setMasterGain(static_cast<float>(masterGain.getValue()));
        return;
    }

    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        if (slider == &bands[static_cast<size_t>(i)])
        {
            engine.setBandGain(i, static_cast<float>(bands[static_cast<size_t>(i)].getValue()));
            return;
        }
    }
}

void MainComponent::buttonClicked(juce::Button* button)
{
    if (button == &deviceButton)
    {
        showAudioSettings();
    }
    else if (button == &flatButton)
    {
        engine.resetAllBands();
        for (auto& s : bands)
            s.setValue(0.0, juce::dontSendNotification);
    }
    else if (button == &bypassButton)
    {
        bypassEnabled = !bypassEnabled;
        engine.setBypass(bypassEnabled);
        bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");
    }
}
