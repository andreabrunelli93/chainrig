#include "LinkSync.h"

#include <algorithm>
#include <cmath>

#if CHAINRIG_LINK
 #include <ableton/Link.hpp>
#endif

#if CHAINRIG_LINK

struct LinkSync::Impl
{
    ableton::Link link { 120.0 };
};

LinkSync::LinkSync() : impl (std::make_unique<Impl>()) {}
LinkSync::~LinkSync()   { impl->link.enable (false); }

bool LinkSync::isAvailable()    { return true; }
int LinkSync::numPeers() const  { return enabled.load() ? (int) impl->link.numPeers() : 0; }

void LinkSync::setEnabled (bool on, double currentBpm)
{
    if (on == enabled.load())
        return;

    if (on)
    {
        // Il tempo di ChainRig va nella sessione prima di accendere (funzioni "app": Link è ancora
        // spento). Accendendo Link crea una sessione nuova con questo tempo; se ne trova una più
        // vecchia (WaveTakt già acceso) la adotta, con il suo tempo. Nessuna pubblicazione in coda:
        // arrivando dopo l'unione strapperebbe il tempo agli altri.
        auto state = impl->link.captureAppSessionState();
        state.setTempo (currentBpm, impl->link.clock().micros());
        impl->link.commitAppSessionState (state);
        localTempo = currentBpm;
    }

    enabled = on;
    impl->link.enable (on);
}

void LinkSync::publishTempo (double bpm)
{
    localTempo = bpm;

    if (enabled.load())   // spento non si accoda niente: all'accensione vale setEnabled
        localChanges.fetch_add (1);
}

double LinkSync::getSessionTempo() const
{
    return enabled.load() ? impl->link.captureAppSessionState().tempo() : 0.0;
}

void LinkSync::setSessionTempoAsPeer (double bpm)
{
    auto state = impl->link.captureAppSessionState();
    state.setTempo (bpm, impl->link.clock().micros());
    impl->link.commitAppSessionState (state);
}

void LinkSync::processBlockStart (std::atomic<double>& bpm) noexcept
{
    if (! enabled.load (std::memory_order_relaxed))
        return;

    auto state = impl->link.captureAudioSessionState();

    // cambio fatto qui: si pubblica e basta (il BPM di ChainRig è già quello)
    if (const auto changes = localChanges.load (std::memory_order_acquire); changes != publishedChanges)
    {
        publishedChanges = changes;
        state.setTempo (localTempo.load (std::memory_order_relaxed), impl->link.clock().micros());
        impl->link.commitAudioSessionState (state);
        lastSessionTempo = state.tempo();   // come Link lo conserva (microsecondi per battito)
        return;
    }

    // tempo nuovo della sessione: da un altro programma
    const double sessionTempo = state.tempo();

    if (std::abs (sessionTempo - lastSessionTempo) < 1.0e-9)
        return;

    lastSessionTempo = sessionTempo;

    // Link tiene il tempo in microsecondi per battito: 123 torna 122,99999. Al centesimo di BPM;
    // fuori dalla gamma di ChainRig lo si limita qui ma non lo si ripubblica (niente gara con gli altri)
    const double value = std::clamp (std::round (sessionTempo * 100.0) / 100.0, minBpm, maxBpm);

    if (std::abs (value - bpm.load (std::memory_order_relaxed)) > 1.0e-9)
    {
        bpm.store (value);
        received.store (true);
    }
}

#else

struct LinkSync::Impl {};

LinkSync::LinkSync() = default;
LinkSync::~LinkSync() = default;

bool LinkSync::isAvailable()                         { return false; }
int LinkSync::numPeers() const                       { return 0; }
void LinkSync::setEnabled (bool, double)             {}
void LinkSync::publishTempo (double bpm)             { localTempo = bpm; }
double LinkSync::getSessionTempo() const             { return 0.0; }
void LinkSync::setSessionTempoAsPeer (double)        {}
void LinkSync::processBlockStart (std::atomic<double>&) noexcept {}

#endif
