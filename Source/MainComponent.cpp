#include "MainComponent.h"
#include <cmath>

MainComponent::MainComponent()
{
    setSize(1280, 820);

    lastStartupError = deviceManager.initialiseWithDefaultDevices(1, 2);
    deviceManager.addAudioCallback(&engine);

    title.setText("ROYAL AUDIO PROCESSOR", juce::dontSendNotification);
    title.setFont(juce::Font(juce::FontOptions(28.0f, juce::Font::bold)));
    title.setColour(juce::Label::textColourId, juce::Colour(0xfff8fafc));
    addAndMakeVisible(title);

    addAndMakeVisible(status);
    updateStatusText();

    for (auto* button : { &deviceButton, &feedbackButton, &clearNotchButton,
                          &limiterButton, &flatButton, &bypassButton })
    {
        button->addListener(this);
        addAndMakeVisible(button);
    }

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

void MainComponent::updateStatusText()
{
    const auto* device = deviceManager.getCurrentAudioDevice();
    if (device == nullptr)
    {
        const juce::String msg = lastStartupError.isNotEmpty()
                                     ? "AUDIO DEVICE: " + lastStartupError
                                     : "AUDIO DEVICE: NOT OPEN";
        status.setColour(juce::Label::textColourId, juce::Colour(0xfffca5a5));
        status.setText(msg, juce::dontSendNotification);
        return;
    }

    juce::String text = "AUDIO ENGINE READY";
    text += "  |  FEEDBACK: ";
    if (feedbackEnabled)
        text += "ON (" + juce::String(engine.getActiveFeedbackNotchCount()) + "/"
                + juce::String(RoyalAudioEngine::maxFeedbackNotches) + " NOTCHES)";
    else
        text += "OFF";

    text += "  |  LIMITER: ";
    if (limiterEnabled)
    {
        const float grDb = engine.getLimiterGainReductionDb();
        text += "-1 dBFS";
        if (grDb < -0.1f)
            text += " [GR " + juce::String(grDb, 1) + " dB]";
    }
    else
    {
        text += "OFF";
    }

    status.setColour(juce::Label::textColourId, juce::Colour(0xff86efac));
    status.setText(text, juce::dontSendNotification);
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
    title.setBounds(24, 16, 460, 48);

    // Top-right button strip (right to left)
    int rx = getWidth() - 20;
    bypassButton.setBounds(rx - 96, 22, 96, 36);       rx -= 104;
    flatButton.setBounds(rx - 98, 22, 98, 36);         rx -= 106;
    limiterButton.setBounds(rx - 106, 22, 106, 36);    rx -= 114;
    clearNotchButton.setBounds(rx - 92, 22, 92, 36);   rx -= 100;
    feedbackButton.setBounds(rx - 116, 22, 116, 36);   rx -= 124;
    deviceButton.setBounds(rx - 130, 22, 130, 36);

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
    updateStatusText();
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
    else if (button == &feedbackButton)
    {
        feedbackEnabled = !feedbackEnabled;
        engine.setFeedbackProtection(feedbackEnabled);
        feedbackButton.setButtonText(feedbackEnabled ? "FEEDBACK: ON" : "FEEDBACK: OFF");
        updateStatusText();
    }
    else if (button == &clearNotchButton)
    {
        engine.resetFeedbackNotches();
        updateStatusText();
    }
    else if (button == &limiterButton)
    {
        limiterEnabled = !limiterEnabled;
        engine.setLimiterEnabled(limiterEnabled);
        limiterButton.setButtonText(limiterEnabled ? "LIMITER: ON" : "LIMITER: OFF");
        updateStatusText();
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
