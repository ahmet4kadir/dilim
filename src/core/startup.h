// Programs that start when the user signs in.
#pragma once
#include "strings.h"

namespace dilim {

enum class StartupSource : uint8_t { User, Machine, Machine32, UserFolder, CommonFolder, Store };

struct StartupEntry {
    StartupSource source = StartupSource::User;
    std::wstring key;        // registry value, file name or package\task
    std::wstring name, publisher, command, path;  // path may be empty
    bool enabled = true;
    bool missing = false;    // the program is gone
    bool locked = false;     // decided by a company policy
    bool forAll() const { return source == StartupSource::Machine || source == StartupSource::Machine32 || source == StartupSource::CommonFolder; }
};

// The program in a command line such as  "C:\A b\c.exe" --tray
std::wstring commandProgram(std::wstring_view command);
// Windows keeps the on/off state of an entry in 12 bytes: an odd first byte
// means off, followed by the time it was turned off.
bool startupEnabled(std::span<const uint8_t> state);
std::vector<uint8_t> startupState(bool enabled, int64_t filetime);

}  // namespace dilim
