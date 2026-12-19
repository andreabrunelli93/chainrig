#pragma once

#include "Engine.h"
#include "Look.h"
#include <juce_audio_utils/juce_audio_utils.h>

//==============================================================================
/** Scelta della scheda audio all'avvio, sopra tutta l'interfaccia.
    Le uscite restano mute (Recorder::setOutputsHeld) finché non si tocca START: sul portatile la scheda
    di sistema è microfono + casse e la catena andrebbe subito in innesco. I cambi fatti qui si applicano
    subito alla scheda (si vede il livello d'ingresso e si può provare l'uscita con Test), ma non si sente
    niente e la scheda non viene salvata fino alla conferma. */
class AudioSetupOverlay final : public juce::Component,
                                private juce::ChangeListener
{
public:
    AudioSetupOverlay (Engine&, std::function<void()> onStarted);
    ~AudioSetupOverlay() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override {}   // i tocchi fuori dal pannello non arrivano alla pedaliera

private:
    /** Caratteri e righe grandi per il dito (il selettore di JUCE li prende dal LookAndFeel). */
    struct Look final : StageLookAndFeel
    {
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        juce::Font getLabelFont (juce::Label&) override;
        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool isMouseOver, bool isDown) override;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void updateWarning();
    void start();

    Engine& engine;
    std::function<void()> onStarted;
    Look look;   // prima dei componenti che lo usano
    juce::Rectangle<int> panel;
    std::unique_ptr<juce::AudioDeviceSelectorComponent> selector;
    juce::ToggleButton dontAskToggle { "Don't ask again: start with this device next time" };
    StageButton startButton { "START" };
    juce::String warning;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioSetupOverlay)
};
