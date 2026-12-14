#pragma once

#include <array>
#include <atomic>
#include <cstdint>

//==============================================================================
/** Tasti tenuti di una tastiera MIDI, per i pedali integrati che suonano note (il Vocoder).
    Uno scrittore solo (il thread MIDI di ChainRig, o il thread audio del plugin che legge il MidiBuffer),
    lettori sul thread audio: atomici rilassati, nessun lock, nessuna allocazione. Pedale di sustain (CC 64):
    un tasto lasciato mentre è giù resta tenuto finché il pedale non si alza. */
struct MidiKeyboardState
{
    std::array<std::atomic<std::uint8_t>, 128> velocity {};   // 0 = tasto su
    std::array<std::atomic<bool>, 128> sustained {};          // lasciato col pedale giù
    std::atomic<bool> sustain { false };
    std::atomic<std::uint32_t> changes { 0 };                 // cambia a ogni messaggio: chi legge può saltare il confronto

    void noteOn (int note, int vel) noexcept
    {
        if (note < 0 || note > 127)
            return;
        if (vel <= 0)
        {
            noteOff (note);
            return;
        }
        velocity[(size_t) note].store ((std::uint8_t) (vel > 127 ? 127 : vel), std::memory_order_relaxed);
        sustained[(size_t) note].store (false, std::memory_order_relaxed);
        changes.fetch_add (1, std::memory_order_release);
    }

    void noteOff (int note) noexcept
    {
        if (note < 0 || note > 127)
            return;
        if (sustain.load (std::memory_order_relaxed) && velocity[(size_t) note].load (std::memory_order_relaxed) > 0)
            sustained[(size_t) note].store (true, std::memory_order_relaxed);
        velocity[(size_t) note].store (0, std::memory_order_relaxed);
        changes.fetch_add (1, std::memory_order_release);
    }

    void setSustain (bool down) noexcept
    {
        sustain.store (down, std::memory_order_relaxed);
        if (! down)
            for (auto& s : sustained)
                s.store (false, std::memory_order_relaxed);
        changes.fetch_add (1, std::memory_order_release);
    }

    void allNotesOff() noexcept
    {
        for (int n = 0; n < 128; ++n)
        {
            velocity[(size_t) n].store (0, std::memory_order_relaxed);
            sustained[(size_t) n].store (false, std::memory_order_relaxed);
        }
        sustain.store (false, std::memory_order_relaxed);
        changes.fetch_add (1, std::memory_order_release);
    }

    /** Velocity del tasto tenuto (anche dal sustain: l'ultima nota), 0 = non suona. */
    int held (int note) const noexcept
    {
        const int v = velocity[(size_t) note].load (std::memory_order_relaxed);
        if (v > 0)
            return v;
        return sustained[(size_t) note].load (std::memory_order_relaxed) ? 64 : 0;
    }

    /** Note On/Off, sustain (CC 64), All Notes Off (CC 123) e All Sound Off (CC 120): true se il messaggio
        era per la tastiera. Gli altri messaggi vanno a chi chiama. */
    template <typename Message>
    bool handle (const Message& m) noexcept
    {
        if (m.isNoteOn())                 { noteOn (m.getNoteNumber(), m.getVelocity()); return true; }
        if (m.isNoteOff())                { noteOff (m.getNoteNumber()); return true; }
        if (m.isSustainPedalOn())         { setSustain (true); return true; }
        if (m.isSustainPedalOff())        { setSustain (false); return true; }
        if (m.isAllNotesOff() || m.isAllSoundOff()) { allNotesOff(); return true; }
        return false;
    }
};

/** La tastiera di ChainRig: Engine ci scrive le note di qualunque porta e canale (thread MIDI).
    Nei plugin AU/VST3 non la scrive nessuno: il pedale usa le note del proprio MidiBuffer. */
namespace MidiKeyboard
{
    inline MidiKeyboardState shared;
}
