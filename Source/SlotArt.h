#pragma once

#include "Engine.h"
#include <optional>

//==============================================================================
/** Immagini dei posti che non sono pedali integrati, nello stesso formato verticale dei pedali
    (440 x 760 unità, PedalArt): testata e cassa per NAM e IR, una cartuccia per le catture
    TONE3000, una scatola neutra con l'icona del tipo per gli altri plugin. Disegni originali. */
namespace SlotArt
{
    enum class Art { ampCab, capture, generic };

    /** Arte scelta dal produttore del plugin (es. "TONE3000" -> capture); nessuna = std::nullopt. */
    std::optional<Art> forManufacturer (const juce::String& manufacturer, const juce::String& pluginName);

    /** Disegna l'immagine nel riquadro 440 x 760 più grande che sta in `area`. */
    void draw (juce::Graphics&, Art, Engine::SlotKind, juce::Rectangle<float> area);

    /** La stessa immagine in un'Image di w x h pixel (per la cache del posto). */
    juce::Image render (Art, Engine::SlotKind, int width, int height);
}
