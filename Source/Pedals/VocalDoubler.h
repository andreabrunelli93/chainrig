#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Doppiatore per la voce (progetto originale, alla maniera del doppiatore a nastro da studio):
    due copie della voce su linee di ritardo, ognuna con un'intonazione che cambia lentamente e a
    caso (come una seconda ripresa cantata da capo), quindi anche il ritardo deriva di qualche ms.
    Niente oscillatore regolare (non è un chorus) e niente frammenti (non è un pitch shifter): le
    copie non hanno giunture.

    Per ogni copia l'intonazione va da un bersaglio al successivo con un incrocio a coseno; i
    bersagli hanno ampiezza 40-100% di DETUNE e segno casuale, ma se il ritardo si è allontanato
    troppo dal suo centro il segno lo riporta indietro. Semi fissi: l'uscita è sempre la stessa.

    Uscita stereo: copia A a sinistra, copia B a destra, allargate da WIDTH. Con WIDTH 0 (predefinito)
    entrambe le copie stanno su tutti e due i canali: i pedali integrati dopo leggono solo il sinistro,
    e così ricevono il doppio intero. Comandi: DOUBLE, DETUNE, TIME, WIDTH. */
class VocalDoubler final : public PedalProcessor
{
public:
    VocalDoubler();

    static Info getInfo();

    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;
    void processCircuitStereo (float* left, float* right, int n) override;

private:
    struct Copy
    {
        juce::Random random;
        double startCents = 0.0, targetCents = 0.0, cents = 0.0;
        int segmentLength = 1, segmentPos = 0;
        double offset = 0.0;            // deriva del ritardo dal centro, in campioni
        double centreScale = 1.0;       // la copia B sta un po' più indietro di A
        double minCents = 0.0, maxCents = 0.0, maxOffset = 0.0;   // per le prove
    };

    void nextTarget (Copy&, double detuneCents);
    double read (double delaySamples) const noexcept;

    BuiltInParameter* level = nullptr;
    BuiltInParameter* detune = nullptr;
    BuiltInParameter* time = nullptr;
    BuiltInParameter* width = nullptr;
    juce::SmoothedValue<float> levelSmoothed, timeSmoothed, widthSmoothed;

    Copy copies[2];
    std::vector<float> buffer;
    int mask = 0, write = 0;
    double sampleRate = 48000.0;
};
