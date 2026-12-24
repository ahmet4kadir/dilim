// Interpretation of Windows file attributes, shared by both scanners.
#pragma once
#include "tree.h"

namespace atlas {

constexpr uint32_t kAttrHidden = 0x2, kAttrSystem = 0x4, kAttrOffline = 0x1000, kAttrRecallOnOpen = 0x40000,
                   kAttrRecallOnDataAccess = 0x400000;

inline uint8_t flagsFromAttributes(uint32_t a) {
    uint8_t f = 0;
    if (a & kAttrHidden) f |= kHidden;
    if (a & kAttrSystem) f |= kSystem;
    if (a & (kAttrOffline | kAttrRecallOnOpen | kAttrRecallOnDataAccess)) f |= kCloud;
    return f;
}
// "Name surrogates" stand for another location: symbolic links, junctions,
// mounted volumes. OneDrive placeholders and compressed files are reparse
// points too, but they are the real thing and must be counted.
inline uint8_t flagsFromReparseTag(uint32_t tag) { return (tag & 0x20000000) ? kLink : 0; }

}  // namespace atlas
