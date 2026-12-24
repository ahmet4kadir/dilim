#pragma once
#include <atomic>

#include "../core/drivers.h"

namespace dilim {

std::vector<DriverInfo> listDrivers();

struct UpdateSearch {
    std::atomic<bool> cancel = false;
    std::vector<DriverUpdate> found;
    HRESULT error = S_OK;
};
// Asks the Windows Update service of this PC, which goes online. Blocks for
// seconds up to minutes; COM must be initialised on the calling thread.
void findDriverUpdates(UpdateSearch& s);

}  // namespace dilim
