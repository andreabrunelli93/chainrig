#pragma once

#include <juce_graphics/juce_graphics.h>

//==============================================================================
/** Disegni incisi sul corpo dei pedali integrati, come Path in un riquadro 200 x 200
    (si scalano con Path::getTransformToScaleToFit). Disegni originali. */
namespace Artwork
{
    /** Parti del disegno: ognuna va riempita a sé (unite in un solo Path, dove si sovrappongono
        con versi diversi la regola "non zero" lascerebbe dei buchi). */
    struct Drawing
    {
        std::vector<juce::Path> fills;   // parti piene, in inchiostro
        std::vector<juce::Path> cuts;    // dettagli in negativo (colore del corpo), sopra le parti piene
        std::vector<juce::Path> overs;   // di nuovo in inchiostro, sopra i tagli (ciò che sta davanti)
        std::vector<juce::Path> overCuts; // tagli sulle parti davanti

        // colore di ogni parte piena, nell'ordine di `fills` (vuoto o mancante = l'inchiostro del pedale):
        // per i disegni a colori, non incisi
        std::vector<juce::Colour> fillColours;

        bool empty() const { return fills.empty(); }
    };

    /** Riquadro che contiene tutte le parti. */
    juce::Rectangle<float> getBounds (const Drawing&);

    /** Centauro centurione: elmo romano con cresta, lancia e scudo, zampa anteriore alzata. */
    Drawing centurionCentaur();

    /** Due bobine di nastro (raggi traforati, mozzo) con il nastro che passa sotto, sulla testina. */
    Drawing tapeReels();

    Drawing hydraulicPress();     // pressa che schiaccia un'onda (compressore OTA)
    Drawing crownedWave();        // corona sopra un'onda contenuta (compressore VCA)
    Drawing screamingTube();      // valvola con le righe dell'urlo (overdrive)
    Drawing sawBlade();           // lama circolare con le scintille (distorsione)
    Drawing twinSheep();          // due pecore, una il clone dell'altra (chorus BBD)
    Drawing threeVoices();        // tre onde sfasate in un cerchio (chorus stereo)
    Drawing jellyfish();          // medusa che pulsa (tremolo)
    Drawing ringedPlanet();       // pianeta con l'anello e gli echi (eco a nastro)
    Drawing rocket();             // razzo in salita con la scia (pitch shifter)
    Drawing octopus();            // polpo: otto braccia, le ottave (octaver)
    Drawing snail();              // chiocciola (swell lento)
    Drawing castleGate();         // porta del castello con la saracinesca (noise gate)
    Drawing mountainSky();
    Drawing octaveAurora();
    Drawing pixelRainbow();       // arcobaleno a quadretti con alcuni blocchi spostati, come un'immagine che si rompe (glitch)       // onde sovrapposte che salgono di ottava in ottava verso le stelle (shimmer)        // montagne sotto un cielo di stelle e la luna (riverbero)
    Drawing diamondEchoes();      // diamante con le copie che sfumano (delay analogico)
    Drawing pixelBounce();        // campioni di un'onda e delle sue ripetizioni (delay digitale)
    Drawing fuzzyEarmuffs();      // paraorecchie di pelo con l'archetto (fuzz)
    Drawing dandelionPuff();      // soffione: la testa di piumini e i semi che volano via (fuzz a due transistor)
    Drawing steeringNote();       // volante d'epoca con una croma al centro e le linee del movimento (overdrive "driver")
    Drawing tapeLoop();           // anello di nastro attorno ai rulli, con la freccia che sale (booster)
    Drawing cryingMoon();
    Drawing spiralGalaxy();
    Drawing cheeseWedge();        // fetta di formaggio con i buchi e un morso (distorsore a op-amp)
    Drawing tulipRow();           // sette tulipani di altezze diverse (equalizzatore grafico)
    Drawing jetContrail();        // aereo a reazione con la scia a spirale (flanger)
    Drawing tunedWave();          // diapason e un'onda che si raddrizza sulla nota (correzione dell'intonazione)
    Drawing starWall();           // muro di mattoni con la stella, i cui echi salgono ad arco e sfumano nell'aria (riverbero da studio)
    Drawing harmonyStack();       // quattro note impilate su un pentagramma, un accordo che canta (armonizzatore)
    Drawing twinNotes();          // due crome, una dietro l'altra come un doppio (doppiatore per la voce)
    Drawing robotChoir();         // testa di robot con la bocca a barre di uno spettro e un'antenna che riceve le note (vocoder)
    Drawing bullhorn();           // megafono a tromba con l'impugnatura e il grilletto, le onde della voce che escono a scatti (voce lo-fi)
    Drawing vintageMic();         // microfono d'epoca a capsula nella forcella, con le onde della voce (canale per la voce)
    Drawing glowingBulb();        // lampadina accesa con il filamento e i raggi ondulati verso quattro fotoresistenze (vibe)
    Drawing frozenNote();         // fiocco di neve con un'onda lunga che non finisce (freeze)
    Drawing singingBird();        // uccello che canta con il becco aperto e le onde della voce (filtro a inviluppo)       // galassia a spirale con due bracci e stelle (phaser)         // luna piena con i crateri che piange e urla, onde del suono (wah)
    Drawing soundholeRosette();   // buca della chitarra acustica con la rosetta, le sei corde e il ponte (preamp per acustica)
}
