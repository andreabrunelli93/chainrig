#include "MacActivity.h"

#import <Foundation/Foundation.h>
#include <cstdlib>
#include <cstring>

namespace MacActivity
{
    void beginLiveActivity()
    {
        if (const char* allow = std::getenv ("CHAINRIG_ALLOW_APP_NAP"); allow != nullptr && std::strcmp (allow, "1") == 0)
            return;

        // Il token va tenuto per tutta la vita del processo: finché esiste, l'attività resta attiva
        static id<NSObject> token = [[NSProcessInfo processInfo]
            beginActivityWithOptions: NSActivityUserInitiated | NSActivityLatencyCritical
                              reason: @"Live audio: MIDI commands must not wait while the window is hidden"];
       #if ! __has_feature(objc_arc)
        [token retain];
       #endif
    }
}
