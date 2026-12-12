#pragma once

#include "PedalProcessor.h"
#include "VoicePitch.h"

//==============================================================================
/** Armonizzatore della voce (progetto originale; il riferimento è il genere degli armonizzatori
    da palco con tonalità e accordi presi dalla chitarra, non un prodotto preciso).

    Altezza: VoicePitch (lo stesso rilevatore di Vocal Tune). Spostamento: TD-PSOLA. Sulla voce si mettono
    marcatori a un periodo l'uno dall'altro, allineati per correlazione con il precedente; ogni voce armonica
    rimette grani di due periodi (finestra di Hann) a passo `periodo / rapporto`, così l'inviluppo dello
    spettro (le formanti) resta quello del cantante. FORMANT ricampiona il grano (±3 semitoni). Somma
    normalizzata con la somma delle finestre. Nessun ritardo sull'asciutto: le armonie escono 2-3 periodi
    dopo (4-25 ms), come un raddoppio; latenza dichiarata 0.

    Note: la nota cantata è quella della scala più vicina al centro dell'altezza (media di 180 ms, il vibrato
    passa); ogni voce sta N gradi sopra o sotto nella scala (MODE Scale) oppure su un tono dell'accordo
    suonato dalla chitarra (MODE Chord: l'intervallo nella scala, poi il tono dell'accordo più vicino).
    TIGHT 0 = la voce segue le deviazioni del cantante (vibrato, stonature), 10 = va dritta alla nota.
    Le deviazioni si misurano sul periodo del grano che esce (allineato nel tempo, nessun inseguimento in ritardo).

    Chitarra: InputKey della catena 0 (lo stadio d'ingresso della chitarra), un blocco intero alla volta
    (la catena della voce può girare prima o dopo quella della chitarra: un blocco di ritardo non conta per
    un'analisi). Cromagramma da una FFT di 4096 punti su una copia a ~12 kHz, accordi maggiori, minori e
    quinte vuote. LEARN: finché è acceso somma il cromagramma, poi Krumhansl-Schmuckler sulle 24 tonalità
    e imposta KEY e SCALE (dal thread dell'interfaccia, come un giro di manopola). Senza la chitarra
    (plugin AU/VST3) ascolta il proprio ingresso.

    HOLD (pedale grande in modo HOLD): le voci congelano l'ultimo grano intonato, l'asciutto continua.

    Uscita stereo, ma con PAN al centro (predefinito) entrambe le voci sono piene su L e R: i pedali
    integrati dopo leggono solo il sinistro. */
class VocalHarmonizer final : public PedalProcessor
{
public:
    VocalHarmonizer();

    static Info getInfo();

    juce::String getDiagnostics() const override;
    bool supportsHold() const override                         { return true; }
    juce::String getPanelGroupName (int group) const override  { return "VOICE " + juce::String (group + 1); }
    juce::String getPanelStatus() const override;
    void editorTick() override;
    void editorClosed() override;
    const std::vector<FactoryPreset>& getFactoryPresets() const override;
    bool keepsOnPreset (const juce::String& id) const override;
    juce::String getPanelValueText (const PanelControl&) const override;
    void setStateInformation (const void*, int) override;

    static constexpr int numVoices = 4;
    static constexpr double splitHz = 3000.0;   // sopra: banda che può essere rumore (respiro, sibilanti)
    static constexpr double analysisLagPeriods = 2.85;   // grano - marcatore letto, in periodi (il minimo con il marcatore sempre pronto)

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;
    void processCircuitStereo (float* left, float* right, int n) override;

private:
    struct Mark { double pos = 0.0; double period = 0.0; double noise = 0.0; };   // pos frazionaria; noise 0-1 = banda alta non periodica

    struct Voice
    {
        BuiltInParameter* interval = nullptr;
        BuiltInParameter* level = nullptr;
        BuiltInParameter* pan = nullptr;
        BuiltInParameter* detune = nullptr;
        BuiltInParameter* delay = nullptr;
        BuiltInParameter* formant = nullptr;

        std::vector<float> acc, weight;      // somma dei grani e delle finestre, nel tempo d'uscita
        double synthNext = 0.0;              // centro del prossimo grano (campioni assoluti)
        double semis = 0.0;                  // intervallo dalla nota cantata (dalle note)
        bool valid = false;
        double env = 0.0, gainL = 0.0, gainR = 0.0, delaySmoothed = 0.0;

        juce::Random random;                 // HUMANIZE: bersagli lenti d'intonazione e di tempo
        juce::Random scatter;                // spostamento casuale della banda alta dei grani
        double humanFrom[2] {}, humanTo[2] {}, humanNow[2] {};
        juce::int64 humanLeft = 0, humanLength = 1;
        juce::int64 grains = 0;
    };

    // note
    void updateNotes();
    int nearestScaleNote (double midi) const;
    int diatonicShift (int note, int steps) const;
    int snapToChord (int target, int sung, int direction) const;

    // PSOLA
    void writeInput (float x) noexcept;
    float readSplit (double pos, double highOffset) const noexcept;
    float readInput (double pos) const noexcept;
    void updateMarks() noexcept;
    const Mark* latestMark (double limit) const noexcept;
    const Mark* nearestMark (double target, double limit) const noexcept;
    void placeGrain (Voice&, int index) noexcept;
    float readVoice (const Voice&, double delaySamples) const noexcept;
    void captureFreeze() noexcept;
    void nextHuman (Voice&) noexcept;

    // chitarra
    void consumeGuitar (const float* data, int n) noexcept;
    void analyseChroma() noexcept;
    void detectChord() noexcept;
    void estimateKey() noexcept;

    BuiltInParameter *harmony = nullptr, *dry = nullptr, *tight = nullptr, *humanize = nullptr;
    BuiltInParameter *mode = nullptr, *key = nullptr, *scale = nullptr, *learn = nullptr;
    std::array<Voice, numVoices> voices;

    double sampleRate = 48000.0;
    VoicePitch pitch;
    juce::int64 now = 0;
    int sungNote = -1;
    juce::int64 lastVoiced = -1000000;
    double activeHoldSamples = 0.0;

    std::vector<float> input, inputLow, inputHigh;   // bande di un crossover Linkwitz-Riley 4° (somma = passa-tutto)
    double lowZ[2][2] {}, highZ[2][2] {};
    double lowB[3] {}, highB[3] {}, splitA1 = 0, splitA2 = 0;
    int inputMask = 0;
    std::array<Mark, 64> marks;
    int markCount = 0, markWrite = 0;
    double lastMark = -1.0;
    juce::int64 markHoldoff = 0;
    double lastMarkPeriod = 0.0, lastMarkNoise = 0.0;
    int accMask = 0, clearLag = 0;
    double dryGain = 1.0, harmonyGain = 0.5;

    // HOLD
    bool frozen = false;
    std::vector<float> freeze;
    double freezeCentre = 0.0, freezePeriod = 0.0;
    bool freezeValid = false;
    std::vector<std::pair<juce::int64, juce::int64>> labHold, labLearn;   // solo prove

    // chitarra
    static constexpr int fftOrder = 11, fftSize = 1 << fftOrder, chromaHop = 256;
    juce::dsp::FFT fft { fftOrder };
    std::vector<float> guitar, fftBuffer, fftWindow;
    int guitarWrite = 0, guitarHopLeft = chromaHop, guitarDecimation = 4, guitarPhase = 0;
    double guitarRate = 12000.0;
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double process (double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    };
    Biquad guitarFilter[2];
    std::uint64_t lastGuitarSerial = 0;
    double chroma[12] {}, smoothChroma[12] {}, learnSum[12] {}, previousRecent = 0.0;
    int hopsSinceOnset = 1000;
    int chordRoot = -1, chordType = 0, chordCandidate = -1, chordCandidateHops = 0;
    bool learning = false;
    int learnFrames = 0;

    // per l'interfaccia (thread audio -> interfaccia)
    std::atomic<int> shownChord { -1 }, learnedKey { -1 }, learnedFrames { 0 }, shownSung { -1 };
    std::atomic<float> learnedConfidence { 0.0f };
    std::atomic<bool> learnedMinor { false };
    double learnSeconds = 0.0;
    bool learnWasOn = false;

    // diagnostica
    juce::int64 markTotal = 0;
    std::array<std::pair<double, int>, 48> chordLog {};
    int chordLogCount = 0;
};
