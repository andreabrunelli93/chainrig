#pragma once

#include "Engine.h"
#include "Look.h"
#include "AudioSetupOverlay.h"
#include "IntroOverlay.h"
#include "UpdateChecker.h"
#include <map>

class MainComponent;

//==============================================================================
/** Un posto della catena visibile (chitarra o voce): numero, disegno del pedale (o della testata, della
    cartuccia, della scatola del tipo), nome, stato (attivo / bypass / spento).
    `index` è la posizione sullo schermo (0-9); slot() il posto vero nel motore. */
class SlotView final : public juce::Component,
                       public juce::TooltipClient,
                       private juce::Timer
{
public:
    SlotView (MainComponent& o, int i) : owner (o), index (i) {}
    int slot() const;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;   // trascinare = spostare il posto
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;   // col mouse: apre l'editor del plugin
    juce::String getTooltip() override;

    /** Dal timer: ridisegna se le manopole del pedale integrato sono cambiate (finestra, preset, MIDI). */
    void repaintIfKnobsChanged();

    /** Dove sta il pedale (in coordinate del posto): il cavo della pedaliera passa alla sua metà. */
    juce::Rectangle<float> getPedalArea() const;

private:
    void paintArt (juce::Graphics&, juce::Rectangle<float> area, bool active);
    juce::String getKnobState() const;
    void timerCallback() override;   // nessun secondo clic arrivato: menu del posto

    MainComponent& owner;
    const int index;
    bool dragging = false;
    juce::Image art;        // immagine del corpo, rifatta solo quando cambiano plugin o misure
    juce::String artKey, paintedKnobs;
};

//==============================================================================
/** Uno dei 4 pedali grandi della catena visibile: LED, nome, posti controllati e CC. */
class BigButton final : public juce::Component,
                        public juce::TooltipClient
{
public:
    BigButton (MainComponent& o, int i) : owner (o), index (i) {}
    int button() const;   // il pedale vero nel motore
    void paint (juce::Graphics&) override;
    juce::String getTooltip() override;
    void mouseDown (const juce::MouseEvent&) override;   // reagisce al tocco, non al rilascio
    void mouseUp (const juce::MouseEvent&) override;     // solo per il modo kill (muto finché è premuto)

private:
    MainComponent& owner;
    const int index;
};

//==============================================================================
/** Preset: freccia indietro | numero e nome | freccia avanti, in un unico pannello. */
class PresetSelector final : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    std::function<void()> onPrev, onNext, onMenu;

    /** position: riga piccola in alto ("PRESET 01 / 05", "SONG 03 / 12 · CLEAN"). */
    void setPreset (const juce::String& name, const juce::String& position, bool unsaved);
    void setAccent (juce::Colour);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    int zoneAt (juce::Point<int>) const;   // -1 indietro, 0 nome, 1 avanti

    juce::String name, position;
    bool unsaved = false;
    int pressedZone = -2;
    juce::Colour accent { Palette::accent };
};

//==============================================================================
/** Interruttore GUITAR | VOICE al posto del vecchio TAP: la metà accesa è la pedaliera mostrata.
    Sulla metà VOICE: MUTED se il microfono è muto (si vede anche dalla chitarra), NO INPUT se è spento. */
class ChainSwitch final : public juce::Component,
                          public juce::SettableTooltipClient
{
public:
    std::function<void (int chain)> onSelect;

    void setState (int shownChain, bool voiceMuted, bool voiceConnected);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    int shown = Engine::guitarChain;
    bool muted = false, connected = false;
};

//==============================================================================
/** Scheda audio e latenza, su due righe compatte allineate a destra. */
class StatusDisplay final : public juce::Component,
                            public juce::SettableTooltipClient
{
public:
    std::function<void()> onClick;   // tocco sulla seconda riga quando mostra un avviso

    void setLines (const juce::String& first, const juce::String& second, bool highlightFirst, bool highlightSecond = false);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::String line1, line2;
    bool highlighted = false, secondHighlighted = false;
};

//==============================================================================
/** Barra laterale con il livello d'uscita delle due catene (G chitarra, V voce, dopo il volume generale),
    la tenuta del picco, la spia CLIP e la manopola del volume generale. Spia e picco sono quelli
    dell'uscita vera (la somma). La spia resta accesa finché non la tocchi. */
class OutputMeter final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit OutputMeter (Engine&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void timerCallback() override;

    Engine& engine;
    juce::Slider volumeKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::Rectangle<float> meterArea, volumeTextArea;
    float level[2] {}, hold[2] {};
    juce::uint32 holdTime[2] {};
    float maxPeak = 0.0f;      // massimo dall'ultimo tocco, in lineare
    bool clipLatched = false;
};

//==============================================================================
/** Barra a sinistra: livello d'ingresso (dopo il gain) con spia CLIP, manopola del gain e MUTE,
    della catena visibile (chitarra o microfono). */
class InputStrip final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit InputStrip (Engine&);
    void setChain (int);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;   // tocco sulla barra: azzera CLIP e picco
    void refresh();

private:
    void timerCallback() override;

    Engine& engine;
    int chain = Engine::guitarChain;
    juce::Slider gainKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    StageButton muteButton { "MUTE", std::nullopt, StageButton::Style::danger };
    juce::Rectangle<float> meterArea, valueArea, gainTextArea;
    float level = 0.0f, hold = 0.0f, maxPeak = 0.0f;
    juce::uint32 holdTime = 0;
    bool clipLatched = false;
};

//==============================================================================
class TunerOverlay final : public juce::Component, private juce::Timer
{
public:
    explicit TunerOverlay (Engine& e) : engine (e) {}
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void visibilityChanged() override;

private:
    void timerCallback() override;

    Engine& engine;
    std::vector<float> history, incoming;
    juce::Array<float> recent;           // ultime frequenze valide, per la mediana
    float displayFreq = 0.0f;
    int framesWithoutSignal = 0;
};

//==============================================================================
class PluginWindow final : public juce::DocumentWindow
{
public:
    PluginWindow (juce::AudioProcessor&, std::function<void()> onClose);
    ~PluginWindow() override;
    void closeButtonPressed() override;

private:
    std::function<void()> onClose;
};

//==============================================================================
class MainComponent final : public juce::Component,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    explicit MainComponent (Engine&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    Engine& getEngine()                 { return engine; }
    bool isEditMode() const             { return editMode; }

    /** Pedaliera mostrata: chitarra o voce. I posti e i pedali sullo schermo sono quelli di questa catena. */
    int getViewChain() const            { return viewChain; }
    void setViewChain (int chain);
    int getViewSlot (int index) const   { return Engine::firstSlot (viewChain) + index; }
    int getViewButton (int index) const { return Engine::firstButton (viewChain) + index; }
    Palette::ChainColours getColours() const { return Palette::forChain (viewChain); }

    void showSlotMenu (int slot);       // posto vero (indice globale)
    void openSlotEditor (int slot);     // finestra del plugin del posto (se c'è)

    // Trascinamento dei posti (coordinate di MainComponent)
    void slotDragStarted (int slot, juce::Point<int> grabOffset);
    void slotDragged (juce::Point<int> position);
    void slotDropped();
    int getDragSource() const           { return dragSource; }
    void paintOverChildren (juce::Graphics&) override;
    void bigButtonPressed (int index);
    void bigButtonReleased (int index);
    void setFullScreen (bool);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void refresh();
    void showPresetMenu();
    void showSettingsMenu();
    void showSetlistEditor (const juce::File& existing);
    static void openDonationPage();
    void showBigButtonEditMenu (int index);
    void showAudioSettings();
    void showPluginChooser();
    void showPluginList();
    void openPluginWindow (juce::AudioProcessor*);
    void askText (const juce::String& title, const juce::String& initial, std::function<void (juce::String)> onOk,
                  bool allowEmpty = false);
    void showError (const juce::String& title, const juce::String& message);
    void launchDialog (const juce::String& title, juce::Component* content);
    void toggleRecording();
    void updateRecButton();
    void updateStatus();
    void updateTooltips();   // testi dei suggerimenti che dipendono dai CC e dalla catena mostrata

    /** Esegue `switchPreset` subito, oppure prima chiede se salvare le modifiche di ognuna delle catene
        che cambieranno (una canzone della scaletta può cambiare anche la voce). */
    void confirmPresetSwitch (juce::Array<int> chainsToSwitch, std::function<void()> switchPreset);
    void saveCurrentPresetAs (int chain, std::function<void()> afterSave);

    // Aggiornamenti: controllo dell'ultima release su GitHub
    juce::String getCurrentVersion() const;
    void checkForUpdates (bool manual);
    void showUpdateDialog();
    void showUpdateDialogWhenFree();   // come sopra, ma dopo eventuali finestre modali aperte
    UpdateChecker updateChecker;
    UpdateChecker::Result availableUpdate;   // .newer = c'è un avviso da mostrare

    StageLookAndFeel lookAndFeel;   // deve vivere più a lungo di tutti i componenti figli
    Engine& engine;
    bool editMode = false;
    int viewChain = Engine::guitarChain;

    PresetSelector presetSelector;
    StageButton tunerButton    { "TUNER", Icons::Ui::tuningFork },
                recButton      { "REC", std::nullopt, StageButton::Style::record },
                tapButton      { "TAP" },          // nell'intestazione della catena, con il BPM
                editButton     { "EDIT" },
                settingsButton { "", Icons::Ui::settings };
    ChainSwitch chainSwitch;
    StatusDisplay statusDisplay;
    juce::Rectangle<int> chainHeader;      // "GUITAR CHAIN" / "VOICE CHAIN", riepilogo e TAP
    juce::Rectangle<int> boardArea;        // la pedaliera: fondo, cavo, IN e OUT
    juce::Image boardImage;                // fondo della pedaliera, rifatto in resized()
    void renderBoard();
    void paintCable (juce::Graphics&);

    int dragSource = -1, dragTarget = -1;
    juce::Point<int> dragPosition, dragGrabOffset;
    juce::Image dragImage;
    int slotAt (juce::Point<int>) const;

    juce::File lastRecording;              // ultimo file salvato, mostrato per qualche secondo
    juce::uint32 lastRecordingShownUntil = 0;

    juce::OwnedArray<SlotView> slotViews;
    juce::OwnedArray<BigButton> bigButtons;
    TunerOverlay tunerOverlay { engine };
    OutputMeter outputMeter { engine };
    struct CoffeeButton final : juce::Button   // sotto il misuratore: logo Buy Me a Coffee, apre la pagina delle donazioni
    {
        CoffeeButton();
        void paintButton (juce::Graphics&, bool isMouseOver, bool isDown) override;
        juce::Image logo;
    } coffeeButton;
    InputStrip inputStrip { engine };
    std::unique_ptr<AudioSetupOverlay> audioSetup;   // scelta della scheda all'avvio (uscite mute fino a START)
    std::unique_ptr<IntroOverlay> intro;             // animazione di avvio, sopra tutto (anche sopra audioSetup)
    void writeIntroFrames (const juce::File& folder);
    juce::TooltipWindow tooltipWindow { nullptr, 700 };   // suggerimenti al passaggio del mouse (non col dito), finestra propria

    std::map<juce::AudioProcessor*, std::unique_ptr<PluginWindow>> pluginWindows;
    std::unique_ptr<juce::AlertWindow> textInput;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
