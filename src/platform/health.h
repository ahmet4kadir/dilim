#pragma once
#include "../core/health.h"

namespace dilim {
// Every physical disk with its own health report. Works without administrator
// rights; the disks are opened without read or write access. Can take a
// moment when a hard disk has to spin up, so call it from a worker.
std::vector<DiskHealth> readDisks();
}  // namespace dilim
