#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

/** Ableton Link: solo il tempo, nei due sensi e senza master (niente trasporto né fase: ChainRig
    non ne ha; quanto 4 come gli altri programmi).

    - I cambi fatti in ChainRig (TAP, BPM a mano, BPM di un preset) passano da publishTempo()
      e il thread audio li pubblica al blocco dopo.
    - Un tempo nuovo della sessione (un altro programma) il thread audio lo scrive direttamente nel
      BPM del play head, così i pedali lo hanno nello stesso blocco. Non torna a publishTempo():
      nessuna eco verso gli altri.

    Compilato con CHAINRIG_LINK; senza, la classe esiste ma resta spenta. */
class LinkSync
{
public:
    LinkSync();
    ~LinkSync();

    static bool isAvailable();       // vero se ChainRig è compilato con Link

    // Thread dell'interfaccia (funzioni "app" di Link)
    /** Accendendo, il tempo attuale di ChainRig diventa quello della sua sessione di Link; se c'è già
        una sessione (un altro programma acceso prima) Link la adotta e vale il tempo di quella. */
    void setEnabled (bool on, double currentBpm);
    bool isEnabled() const           { return enabled.load(); }
    int numPeers() const;

    /** Un cambio di tempo fatto in ChainRig: va pubblicato su Link (solo se acceso). */
    void publishTempo (double bpm);

    /** Vero se dall'ultima lettura un tempo arrivato da Link è stato scritto nel BPM. */
    bool takeReceivedTempo()         { return received.exchange (false); }

    /** Tempo della sessione di Link (le prove); 0 se spento. */
    double getSessionTempo() const;

    /** Le prove: cambia il tempo della sessione come farebbe un altro programma. */
    void setSessionTempoAsPeer (double bpm);

    // Thread audio: niente allocazioni né lock (funzioni "audio" di Link)
    /** Inizio di ogni blocco della scheda audio, prima della catena. */
    void processBlockStart (std::atomic<double>& bpm) noexcept;

    static constexpr double minBpm = 30.0, maxBpm = 300.0;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;

    std::atomic<bool> enabled { false }, received { false };
    std::atomic<double> localTempo { 120.0 };
    std::atomic<std::uint32_t> localChanges { 0 };

    // solo thread audio
    std::uint32_t publishedChanges = 0;
    double lastSessionTempo = -1.0;
};
