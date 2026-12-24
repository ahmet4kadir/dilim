#pragma once
#include "../core/startup.h"

namespace dilim {

// Where to look. Tests put their own registry file and folders here.
struct StartupPlaces {
    HKEY user = HKEY_CURRENT_USER, machine = HKEY_LOCAL_MACHINE;
    std::wstring userFolder, commonFolder;
};
StartupPlaces startupPlaces();  // this PC

// Needs COM on the calling thread, to read shortcuts.
std::vector<StartupEntry> listStartup(const StartupPlaces& places);
// Turns an entry on or off the way Task Manager does. The entry itself is
// never removed, so it can always be turned on again. False: no permission.
bool setStartup(const StartupPlaces& places, const StartupEntry& entry, bool enabled);

}  // namespace dilim
