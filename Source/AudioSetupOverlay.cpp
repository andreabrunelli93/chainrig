#include "AudioSetupOverlay.h"

using namespace juce;

namespace
{
    constexpr int panelWidth = 880, panelHeight = 700, rowHeight = 56, margin = 44;
}

//==============================================================================
Font AudioSetupOverlay::Look::getComboBoxFont (ComboBox&)          { return Fonts::text (21.0f); }
Font AudioSetupOverlay::Look::getLabelFont (Label&)                { return Fonts::text (19.0f); }
Font AudioSetupOverlay::Look::getTextButtonFont (TextButton&, int) { return Fonts::display (16.0f); }

void AudioSetupOverlay::Look::drawToggleButton (Graphics& g, ToggleButton& button, bool isMouseOver, bool)
{
    auto bounds = button.getLocalBounds().toFloat();
    const auto box = bounds.removeFromLeft (bounds.getHeight()).reduced (8.0f);
    const bool on = button.getToggleState();

    g.setColour (on ? Palette::accent : (isMouseOver ? Palette::panelLight : Palette::cardOff));
    g.fillRoundedRectangle (box, 6.0f);
    g.setColour (on ? Palette::accent : Palette::borderLight);
    g.drawRoundedRectangle (box, 6.0f, 1.5f);

    if (on)
    {
        Path tick;
        tick.startNewSubPath (box.getX() + box.getWidth() * 0.24f, box.getCentreY());
        tick.lineTo (box.getX() + box.getWidth() * 0.43f, box.getBottom() - box.getHeight() * 0.27f);
        tick.lineTo (box.getRight() - box.getWidth() * 0.22f, box.getY() + box.getHeight() * 0.27f);
        g.setColour (Palette::background);
        g.strokePath (tick, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    bounds.removeFromLeft (10.0f);
    g.setColour (Palette::text);
    g.setFont (Fonts::text (19.0f));
    g.drawText (button.getButtonText(), bounds, Justification::centredLeft, true);
}

//==============================================================================
AudioSetupOverlay::AudioSetupOverlay (Engine& e, std::function<void()> onStartedToCall)
    : engine (e), onStarted (std::move (onStartedToCall))
{
    setLookAndFeel (&look);

    // 256 canali minimi = niente elenchi dei canali (righe da 22 px, troppo piccole per il dito):
    // restano tipo, uscita (con Test), ingresso (con il livello), frequenza e buffer.
    // I canali si scelgono poi nel menu (ingresso della chitarra e della voce, uscite della voce).
    selector = std::make_unique<AudioDeviceSelectorComponent> (engine.deviceManager, 256, 256, 256, 256,
                                                               false, false, false, false);
    selector->setItemHeight (rowHeight);
    addAndMakeVisible (*selector);

    dontAskToggle.setToggleState (! engine.getAskAudioDeviceAtStartup(), dontSendNotification);
    addAndMakeVisible (dontAskToggle);

    startButton.setToggleState (true, dontSendNotification);   // pieno, colore d'accento
    startButton.setTitle ("Start with this audio device");
    startButton.onClick = [this] { start(); };
    addAndMakeVisible (startButton);

    engine.deviceManager.addChangeListener (this);
    updateWarning();
}

AudioSetupOverlay::~AudioSetupOverlay()
{
    engine.deviceManager.removeChangeListener (this);
    selector.reset();
    setLookAndFeel (nullptr);
}

void AudioSetupOverlay::changeListenerCallback (ChangeBroadcaster*)
{
    updateWarning();
}

void AudioSetupOverlay::updateWarning()
{
    const auto setup = engine.deviceManager.getAudioDeviceSetup();
    auto* device = engine.deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
        warning = "No audio device is open: choose an output.";
    else if (Engine::isBuiltInAudioDevice (setup.inputDeviceName, true) && Engine::isBuiltInAudioDevice (setup.outputDeviceName, false))
        warning = "Built-in microphone and speakers: the sound will feed back. Use headphones or your audio interface.";
    else
        warning = {};

    startButton.setEnabled (device != nullptr);
    repaint();
}

void AudioSetupOverlay::start()
{
    if (engine.deviceManager.getCurrentAudioDevice() == nullptr)
        return;

    engine.confirmAudioDevice (! dontAskToggle.getToggleState());

    if (onStarted != nullptr)
        onStarted();   // MainComponent toglie questa finestra (in modo asincrono)
}

//==============================================================================
void AudioSetupOverlay::paint (Graphics& g)
{
    g.fillAll (Palette::background.withAlpha (0.93f));

    g.setColour (Palette::panel);
    g.fillRoundedRectangle (panel.toFloat(), 18.0f);
    g.setColour (Palette::borderLight);
    g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 18.0f, 1.0f);

    auto area = panel.reduced (margin, 36);

    g.setColour (Palette::text);
    g.setFont (Fonts::display (30.0f));
    g.drawText ("AUDIO DEVICE", area.removeFromTop (40), Justification::centredLeft, false);
    area.removeFromTop (8);

    g.setColour (Palette::textDim);
    g.setFont (Fonts::text (19.0f));
    g.drawText ("ChainRig stays silent until you press START.", area.removeFromTop (28), Justification::centredLeft, true);

    const auto missing = engine.getMissingAudioDeviceName();
    auto notice = area.removeFromTop (30);
    if (missing.isNotEmpty())
    {
        g.setColour (Palette::accent);
        g.drawText ("\"" + missing + "\" was not found. Connect it, or choose another device.", notice, Justification::centredLeft, true);
    }

    // avviso sotto il selettore, sopra la casella
    if (warning.isNotEmpty())
    {
        const auto box = dontAskToggle.getBounds().translated (0, -58).withHeight (44).withRight (panel.getRight() - margin);
        g.setColour (Palette::danger.withAlpha (0.14f));
        g.fillRoundedRectangle (box.toFloat(), 10.0f);
        g.setColour (Palette::danger);
        g.setFont (Fonts::text (18.0f, true));
        g.drawFittedText (warning, box.reduced (14, 2), Justification::centredLeft, 2);
    }
}

void AudioSetupOverlay::resized()
{
    panel = Rectangle<int> (jmin (panelWidth, getWidth() - 40), jmin (panelHeight, getHeight() - 40))
                .withCentre (getLocalBounds().getCentre());

    auto area = panel.reduced (margin, 36);
    area.removeFromTop (40 + 8 + 28 + 30 + 12);   // titolo, sottotitolo, avviso della scheda mancante

    auto bottom = area.removeFromBottom (72);
    startButton.setBounds (bottom.removeFromRight (240));
    bottom.removeFromRight (20);
    dontAskToggle.setBounds (bottom.withSizeKeepingCentre (bottom.getWidth(), 48));

    area.removeFromBottom (74);   // avviso (microfono e casse del computer)
    selector->setBounds (area);
}
