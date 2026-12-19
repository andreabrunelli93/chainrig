#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Freeze che segue la chitarra (progetto originale; i tre modi e i comandi vengono dal manuale di un pedale
    "synth engine" famoso, il suono è pensato come un pad di sottofondo).

    Cattura: due finestre Hann di ~85 ms (N/8 di distanza) sul segnale del posto; picchi dello spettro (fino a 96),
    ampiezza con la parabola sul logaritmo, frequenza dalla differenza di fase (le note ferme escono esatte);
    picchi entro 25 cent fusi in uno (niente battimenti lenti), acuti ammorbiditi sopra 4 kHz.

    Suono: un banco di oscillatori (fino a 256) che resta acceso tra una cattura e l'altra. Una parziale nuova alla
    stessa altezza di un oscillatore (entro 30 cent) cambia solo il suo volume e glissa all'altezza nuova; le altre
    entrano lente e quelle che non servono più escono. Così il pad accompagna l'armonia invece di ripartire a ogni nota
    (la prima prova, che sostituiva il suono a ogni nota con 40 ms di dissolvenza, pulsava "come un rotary").
    GLISS: rapporto d'altezza tra il suono vecchio e il nuovo (correlazione degli spettri su scala logaritmica, a
    semitoni, ±2 ottave); le parziali vengono abbinate nello spazio trasposto e glissano: una nota singola fa un
    portamento vero, un accordo si sposta tutto insieme.

    Modi (selettore MODE): Auto (predefinito) cattura ogni nota nuova da sola: rilevatore d'attacchi a flusso
    spettrale sull'ingresso pulito della catena (InputKey: funziona anche dopo un fuzz), soglia SENS; una pennata
    fa ripartire la finestra di cattura (fino a 200 ms), così l'accordo è intero. SPEED = quanto dura il suono
    (0 corto, 10 infinito). Latch: ogni pressione cattura e si somma (SPEED = LAYER, volume degli strati vecchi).
    Momentary: suona finché il pedale è premuto (SPEED = attacco e rilascio).

    Pedale grande: in modo HOLD (supportsHold) Momentary = premuto/rilasciato, Latch = ogni pressione una cattura,
    doppio tocco spegne; Auto acceso da solo, tenuto premuto = non accetta note nuove e tiene il suono, doppio tocco
    spegne/accende. Con un pedale normale l'accensione è una cattura (Latch/Momentary) o l'inizio dell'ascolto (Auto);
    lo spegnimento fa sfumare il suono (processBlockBypassed aggiunge la coda all'asciutto).

    Tutto è contato in campioni dall'avvio (analisi ogni 256, oscillatori a gruppi di 16): stessa uscita a ogni misura
    di blocco, tranne il pedale HOLD (letto una volta per blocco). */
class SpectralFreeze final : public PedalProcessor
{
public:
    SpectralFreeze();

    static Info getInfo();
    static const juce::StringArray& modeNames();
    enum Mode { latch = 0, momentary = 1, autoMode = 2 };

    bool supportsHold() const override   { return true; }
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using PedalProcessor::processBlockBypassed;
    const std::vector<FactoryPreset>& getFactoryPresets() const override;
    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    static constexpr int maxOsc = 256, maxPartials = 96, sub = 16, fluxHistory = 40;

    struct Partial { double omega, cents; float amp; };   // cents = 1200 log2 (omega): confronti senza logaritmi

    void run (float* samples, int n, bool bypassed);
    void readHold();
    const float* keyFor (int n);
    void analyseOnsetFrame();
    void onset (juce::int64 t);
    void schedule (juce::int64 t);
    bool capture();                   // sul segnale degli ultimi N + h campioni; false = troppo debole
    void applyCapture (int count);
    int estimateShift (int count);
    void releaseAll (double seconds);
    void updateAndRender();
    int addOscillator (double omega);
    double coefFor (double seconds) const;

    BuiltInParameter* speed = nullptr;
    BuiltInParameter* gliss = nullptr;
    BuiltInParameter* sens = nullptr;
    BuiltInParameter* dry = nullptr;
    BuiltInParameter* effect = nullptr;
    BuiltInParameter* mode = nullptr;

    double sampleRate = 48000.0;
    juce::int64 now = 0;

    // memoria del segnale del posto e della chiave
    std::vector<float> own, key;
    int ownMask = 0, keyMask = 0;

    // cattura
    int fftOrder = 12, N = 4096, h = 512;
    std::unique_ptr<juce::dsp::FFT> captureFft;
    std::vector<float> window, bufA, bufB, magB, omegaB;
    double windowSum = 1.0;
    std::vector<std::pair<float, int>> peakList;
    std::array<Partial, maxPartials> partials {};
    std::array<bool, maxPartials> partialUsed {};

    // rilevatore d'attacchi
    int onOrder = 11, onN = 2048, onHop = 256, kMin = 3, kMax = 233;
    std::unique_ptr<juce::dsp::FFT> onsetFft;
    std::vector<float> onWindow, onBuf, logPrev1, logPrev2;
    double onWindowSum = 1.0;
    std::array<float, fluxHistory> fluxes {};
    int fluxCount = 0;
    float flux1 = 0.0f, flux2 = 0.0f, level1 = -200.0f;
    juce::int64 lastOnset = -1000000;
    bool pending = false;
    juce::int64 pendingFirst = 0, captureAt = 0;

    // banco di oscillatori (struttura di array)
    int count = 0;
    std::array<double, maxOsc> re {}, im {}, rc {}, rs {}, omega {}, omegaTarget {}, targetCents {}, glideStep {};
    std::array<int, maxOsc> glideLeft {};
    std::array<float, maxOsc> amp {}, ampPrev {}, target {}, coef {};
    std::array<float, sub> wet {};
    std::array<float, 840> specOld {}, specNew {};

    // stato dei modi
    bool on = true, armed = false, frozen = false, wasBypassed = true, inBypass = false;
    bool holdAttached = false, held = false;
    juce::int64 lastPress = -1000000;
    std::vector<std::pair<juce::int64, juce::int64>> labHold;   // CHAINRIG_LAB_HOLD (solo prove)

    juce::SmoothedValue<float> dryGain, wetGain;
    std::uint64_t lastSerial = 0;
    int keyCursor = 0;

    // diagnostica
    std::atomic<int> onsets { 0 }, captures { 0 }, maxActive { 0 }, keyedBlocks { 0 }, blocks { 0 };
    std::atomic<float> partialSum { 0.0f };
};
