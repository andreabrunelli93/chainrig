#include "NoiseGate.h"
#include "InputKey.h"

using namespace juce;

namespace
{
    constexpr double hysteresisDb = 6.0;
    constexpr double holdSeconds = 0.040;
    constexpr double detectorAttackSeconds = 0.001;
    constexpr double detectorReleaseSeconds = 0.020;
    constexpr double attackSeconds = 0.0003;
}

NoiseGate::Info NoiseGate::getInfo()
{
    Info i;
    i.identifier = "ChainRig Noise Gate";
    i.name = "Noise Gate";
    i.descriptiveName = "Noise gate keyed from the guitar input (built-in)";
    i.category = "Utility";          // non "Dynamics": il posto non deve diventare COMP
    i.menuCategory = "Dynamics";
    i.uniqueId = 0x4e475431;         // "NGT1"
    i.oversamplingOrder = 0;         // solo un guadagno: niente oversampling, niente latenza

    i.look.enclosureTop = Colour (0xff2b2d30);
    i.look.enclosureBottom = Colour (0xff17181a);
    i.look.ink = Colour (0xffd9f26a);
    i.look.knob = Colour (0xff0e0e0e);
    i.look.pointer = Colour (0xffd9f26a);
    i.look.led = Colour (0xff9cff3b);
    i.look.subtitle = "INPUT-KEYED";
    i.look.emblem = Artwork::castleGate();
    i.look.wear = 0.1f;
    return i;
}

NoiseGate::NoiseGate() : PedalProcessor (getInfo())
{
    threshold = addKnob ("threshold", "Threshold", 4.0f);   // -66 dBFS
    decay     = addKnob ("decay",     "Decay",     4.0f);   // 126 ms
    reduction = addKnob ("reduction", "Reduction", 10.0f);  // muto
    inputKey  = addSwitch ("inputKey", "Input Key", true);
}

void NoiseGate::prepareCircuit (double rate)
{
    sampleRate = rate;
    detectorAttack = 1.0 - std::exp (-1.0 / (detectorAttackSeconds * rate));
    detectorRelease = std::exp (-1.0 / (detectorReleaseSeconds * rate));
    attackCoeff = 1.0 - std::exp (-1.0 / (attackSeconds * rate));
    holdSamples = (int) std::ceil (holdSeconds * rate);
    envelope = 0.0;
    gain = floorGain (reduction->get());
    open = false;
    belowCount = 0;
    lastSerial = 0;
    keyCursor = 0;
}

void NoiseGate::processCircuit (float* samples, int n)
{
    // chiave: l'ingresso della catena (chitarra o microfono), se c'è un blocco nuovo e copre questi campioni
    // (PedalProcessor può dividere il blocco: il cursore avanza tra una chiamata e l'altra)
    const float* key = nullptr;
    if (inputKey->isOn())
    {
        const auto& block = InputKey::blocks[(size_t) getInputKeySource()];
        const auto serial = block.serial.load (std::memory_order_acquire);
        if (serial != lastSerial)
        {
            lastSerial = serial;
            keyCursor = 0;
        }
        if (serial != 0 && keyCursor + n <= block.size)
            key = block.samples.data() + keyCursor;
        keyCursor += n;
    }

    const double openLevel = Decibels::decibelsToGain (thresholdDb (threshold->get()));
    const double closeLevel = openLevel * Decibels::decibelsToGain (-hysteresisDb);
    const double closeStep = std::pow (10.0, -60.0 / 20.0 / (decaySeconds (decay->get()) * sampleRate));
    const double floor = floorGain (reduction->get());

    for (int i = 0; i < n; ++i)
    {
        const double x = std::abs ((double) (key != nullptr ? key[i] : samples[i]));
        // media del raddrizzato (attacco 1 ms, rilascio 20 ms), non il picco: il rumore ha picchi 10-12 dB
        // sopra il suo valore efficace e con il picco istantaneo teneva il gate aperto anche 12 dB sopra
        envelope = x > envelope ? envelope + (x - envelope) * detectorAttack : envelope * detectorRelease;

        if (envelope >= openLevel)
        {
            if (! open)
                ++openings;
            open = true;
            belowCount = 0;
        }
        else if (open && envelope < closeLevel && ++belowCount >= holdSamples)
        {
            open = false;
        }
        else if (envelope >= closeLevel)
        {
            belowCount = 0;
        }

        if (open)
            gain += (1.0 - gain) * attackCoeff;
        else if (gain > floor)
            gain = jmax (floor, gain * closeStep);
        else
            gain += (floor - gain) * attackCoeff;   // REDUCTION girata verso meno taglio: sale senza scatto

        samples[i] = (float) (samples[i] * gain);
        openSamples += open ? 1 : 0;
    }

    totalSamples += n;
    keyedSamples += key != nullptr ? n : 0;
}

String NoiseGate::getDiagnostics() const
{
    return "aperture " + String (openings) + ", aperto " + String (100.0 * (double) openSamples / (double) jmax ((int64) 1, totalSamples), 1)
         + "% del tempo, chiave dall'ingresso " + String (100.0 * (double) keyedSamples / (double) jmax ((int64) 1, totalSamples), 1) + "%";
}
