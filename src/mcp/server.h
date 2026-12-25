// The Model Context Protocol as far as a server that only has tools needs it:
// one JSON message per line in, at most one per line out. Speaks the current
// revision, where every request describes itself, and the older ones that
// start with "initialize".
#pragma once
#include "tools.h"

namespace dilim::mcp {

class Server {
public:
    explicit Server(Toolbox& tools) : tools_(tools) {}
    // Empty when the message needs no answer.
    std::string handle(std::string_view line);

private:
    Json result(const std::string& method, const Json& params, bool modern);
    Toolbox& tools_;
    bool initialized_ = false;
};

// Serves standard input until it is closed.
int serve(Toolbox& tools);

}  // namespace dilim::mcp
