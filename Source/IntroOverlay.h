#pragma once

#include "Look.h"

//==============================================================================
/** Animazione di avvio (5,7 s), sopra tutta l'interfaccia, disegnata dal logo (assets/logo.svg):

      0 - 1050   il plettro entra girando dall'alto a destra e si ferma al suo posto
    700 - 2700   il rig (la corona dentata) arriva rotolando da sinistra e si ferma con il taglio attorno al plettro;
                 all'arrivo il plettro pulsa e parte un'onda
   2600 - 3500   CHAINRIG entra lettera per lettera da sotto, poi un cavo si stende sotto il nome
   3600 - 4300   la versione si scrive un carattere alla volta
   5000 - 5700   tutto si dissolve e scopre ChainRig (o la finestra della scheda audio)

    Un tocco salta subito alla dissolvenza. L'audio non aspetta l'animazione. */
class IntroOverlay final : public juce::Component
{
public:
    IntroOverlay (juce::String version, std::function<void()> onFinished);

    static constexpr double lengthMs = 5700.0, fadeAtMs = 5000.0;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    /** Solo per le prove: ferma l'animazione a questo istante (ms) e la ridisegna. */
    void showFrameForTest (double ms);

private:
    void tick();
    double now() const;

    juce::String version;
    std::function<void()> onFinished;
    juce::VBlankAttachment vblank;
    double startMs = 0.0, skipOffsetMs = 0.0, frozenMs = -1.0;
    bool finished = false;
    juce::Path gear, pick;   // nelle coordinate del logo (512 x 512)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IntroOverlay)
};
