#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Disegno dei pedali integrati, in verticale come un pedale vero: spia in alto, manopole,
    selettori e interruttori, disegno, nome, interruttore a pedale in basso.
    Tutto è in unità di un pedale di 440 x 760 e si scala: lo usano la finestra (PedalEditor,
    1 unità = 1 pixel) e la miniatura nel posto della catena (MainComponent). */
namespace PedalArt
{
    constexpr float width = 440.0f, height = 760.0f;

    // angoli delle manopole (quelli predefiniti di Slider: da circa le 7 alle 5)
    constexpr float startAngle = juce::MathConstants<float>::pi * 1.2f;
    constexpr float endAngle   = juce::MathConstants<float>::pi * 2.8f;

    struct Layout
    {
        juce::Rectangle<float> body, art, name, footswitch;
        juce::Point<float> led;
        std::vector<juce::Rectangle<float>> knobs;     // la manopola, senza le tacche intorno
        std::vector<juce::Rectangle<float>> buttons;   // prima i selettori, poi gli interruttori
        std::vector<juce::Rectangle<float>> faders;    // corsa del cappuccio di ogni cursore (centro: dall'alto al basso)
        int nameLines = 1;
    };

    Layout layout (const PedalProcessor&);
    juce::Rectangle<float> labelArea (juce::Rectangle<float> knob);
    juce::Rectangle<float> valueArea (juce::Rectangle<float> knob);

    /** Tutto ciò che non cambia: corpo, usura, tacche, etichette, fondo dei pulsanti, disegno, nome,
        interruttore a pedale. pixelsPerUnit: 2 per la finestra, circa 0,25 per la miniatura.
        withFootswitch false: al suo posto la finestra mette l'elemento PRESET (pedali con preset di fabbrica). */
    juce::Image renderEnclosure (const PedalProcessor&, float pixelsPerUnit, bool withFootswitch = true);

    void drawKnob (juce::Graphics&, juce::Rectangle<float> knob, float position01, const PedalProcessor::Look&,
                   int knobIndex = -1);
    /** Cappuccio di un cursore nella sua corsa: position01 = 0 in basso, 1 in alto. */
    void drawFader (juce::Graphics&, juce::Rectangle<float> travel, float position01, const PedalProcessor::Look&);
    juce::Rectangle<float> faderLabelArea (juce::Rectangle<float> travel);
    juce::Rectangle<float> faderValueArea (juce::Rectangle<float> travel);

    void drawLed (juce::Graphics&, juce::Point<float> centre, bool lit, const PedalProcessor::Look&);

    /** Il riquadro 440 x 760 più grande che sta in `area`, centrato. */
    juce::Rectangle<float> fit (juce::Rectangle<float> area);

    /** Miniatura: l'immagine del corpo (renderEnclosure) in `area`, poi manopole ai valori attuali e spia. */
    void drawThumbnail (juce::Graphics&, const PedalProcessor&, const juce::Image& enclosure,
                        juce::Rectangle<float> area, bool lit);
}
