#pragma once

#include <array>
#include <atomic>
#include <cstdint>

//==============================================================================
/** Il segnale all'ingresso di ogni catena (dopo il gain d'ingresso), per i pedali che
    vogliono decidere in base al suono pulito anche se stanno dopo una distorsione (il noise gate,
    come il loop send/return dei noise suppressor a pedale).

    Uno per catena (0 chitarra, 1 voce): un noise gate sulla voce si apre con il microfono, non con la chitarra.
    Lo scrive lo stadio d'ingresso (TunerProcessor) all'inizio di ogni blocco; i posti lo leggono nello
    stesso blocco, dopo, sullo stesso thread audio (il grafo elabora i nodi in ordine). `serial` cambia a
    ogni blocco: chi legge riparte dall'inizio quando lo vede cambiare. Nessuna allocazione. */
namespace InputKey
{
    constexpr int capacity = 8192;

    struct Block
    {
        std::array<float, capacity> samples {};
        int size = 0;                              // 0 = blocco troppo lungo o nessun ingresso
        std::atomic<std::uint64_t> serial { 0 };   // 0 = mai scritto (strumenti senza stadio d'ingresso)
    };

    constexpr int numSources = 2;
    inline std::array<Block, numSources> blocks;

    inline void publish (int source, const float* data, int n) noexcept
    {
        auto& block = blocks[(size_t) source];

        if (n <= capacity)
        {
            for (int i = 0; i < n; ++i)
                block.samples[(size_t) i] = data[i];
            block.size = n;
        }
        else
        {
            block.size = 0;
        }
        block.serial.fetch_add (1, std::memory_order_release);
    }
}
