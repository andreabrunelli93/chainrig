#pragma once

#include "PedalProcessor.h"
#include "MidiKeyboard.h"

//==============================================================================
/** "Vocoder": vocoder a canali (progetto originale). La voce (modulante) decide, banda per banda, quanto
    passa della portante: un synth polifonico suonato dalla tastiera MIDI oppure la chitarra (l'ingresso
    della catena 0, come la chiave dell'armonizzatore).
      voce -> 20 bande (due passa-banda in serie, 120 Hz … 7,5 kHz) -> inviluppi (RESPONSE)
      portante -> le stesse 20 bande -> × inviluppo della banda della voce (spostata da FORMANT) -> somma
      + SIBILANCE (la voce sopra 5 kHz, solo mentre la portante suona) -> LEVEL, + DRY (voce asciutta)
    Synth: 8 voci, dente di sega o quadra con PolyBLEP, due oscillatori per voce stonati da ENSEMBLE,
    OCTAVE, RELEASE; senza tasti tenuti non esce niente. La chitarra viene sbiancata banda per banda
    (il vocoder segue lo spettro della voce, non quello della chitarra). Nei plugin AU/VST3 le note arrivano
    dal MidiBuffer e la chitarra non c'è: con FROM Guitar suona il synth. */
class ChannelVocoder final : public PedalProcessor
{
public:
    ChannelVocoder();

    static Info getInfo();

    const std::vector<FactoryPreset>& getFactoryPresets() const override;
    juce::String getDiagnostics() const override;

    static constexpr int numBands = 20, numVoices = 8;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;
    void handleMidi (const juce::MidiBuffer&) override;

private:
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float process (float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() noexcept   { z1 = z2 = 0; }
    };

    struct Band
    {
        Biquad voice[2], carrier[2];
        float voiceEnv = 0, carrierEnv = 0;
        float tilt = 1;     // compensazione della pendenza del dente di sega (radice della frequenza)
    };

    struct SynthVoice
    {
        int note = -1;
        bool held = false;
        float amp = 0, velocity = 0;
        double phase[2] {}, increment[2] {};
        juce::uint32 age = 0;
    };

    void updateVoices();
    float renderSynth() noexcept;
    float nextGuitarSample() noexcept;

    BuiltInParameter* level = nullptr;
    BuiltInParameter* dry = nullptr;
    BuiltInParameter* sibilance = nullptr;
    BuiltInParameter* response = nullptr;
    BuiltInParameter* formant = nullptr;
    BuiltInParameter* release = nullptr;
    BuiltInParameter* ensemble = nullptr;
    BuiltInParameter* carrierMode = nullptr;
    BuiltInParameter* wave = nullptr;
    BuiltInParameter* octave = nullptr;
    juce::SmoothedValue<float> levelS, dryS, sibilanceS, formantS;

    std::array<Band, numBands> bands;
    Biquad sibilanceFilter[2];
    std::array<SynthVoice, numVoices> voices;
    MidiKeyboardState local;            // note del MidiBuffer (plugin AU/VST3)
    juce::uint32 lastChanges = 0xffffffffu, voiceClock = 0;
    int lastOctave = -100, lastWave = -1;
    float lastEnsemble = -1.0f;

    double sampleRate = 48000.0;
    float envAttack = 0, envRelease = 0, ampAttack = 0, ampRelease = 0, activityCoeff = 0;
    float activity = 0;                 // la portante suona (0 … 1): fa passare SIBILANCE
    float maxOut = 0;
    float gateEnv = 0, gateAttack = 0, gateRelease = 0;

    // solo prove (pedal_lab_render): CHAINRIG_LAB_NOTES="0-2:48,55,60;2.5-4:50" = tasti tenuti nel tempo (secondi)
    struct LabChord { juce::int64 start = 0, end = 0; std::vector<int> notes; };
    std::vector<LabChord> labNotes;
    juce::int64 now = 0;
    void applyLabNotes();

    // chitarra dall'ingresso della catena 0
    std::uint64_t lastGuitarSerial = 0;
    int guitarCursor = 0;
    int guitarBlocks = 0;
};
