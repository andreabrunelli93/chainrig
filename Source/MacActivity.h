#pragma once

namespace MacActivity
{
    /** macOS: dichiara al sistema un'attività dal vivo sensibile alla latenza, così App Nap non
        rallenta il thread dell'interfaccia (da cui passano i comandi MIDI) quando la finestra non
        si vede (per esempio un'altra app a tutto schermo davanti). Impedisce anche lo stop del Mac
        per inattività finché l'app è aperta; lo schermo può ancora spegnersi.
        CHAINRIG_ALLOW_APP_NAP=1 la salta (solo per le prove). Sulle altre piattaforme non fa nulla. */
    void beginLiveActivity();
}
