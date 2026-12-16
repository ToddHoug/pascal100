#pragma once
//
// THE LINE UNDER THE DECORATORS. A unit's stream may be wrapped: the console's FilterStream,
// a --log TeeStream, a --mirror MirrorStream, the --mcp console's SharedStream, and the
// AgentTap that every line has under --mcp. A tool that needs the endpoint itself (the MCP
// server's ScriptedStream, the MOUSE command's MouseStream, a terminal window's
// TerminalStream) peels them off here, in one place.
#include "host/agent_tap.h"
#include "host/filter.h"
#include "host/mirror_stream.h"
#include "host/stream.h"
#include "host/tee_stream.h"

namespace altair {

template <class T>
T* innerAs(ByteStream* s) {
    while (s) {
        if (auto* t = dynamic_cast<T*>(s)) return t;
        if (auto* f = dynamic_cast<FilterStream*>(s)) { s = f->inner(); continue; }
        if (auto* mir = dynamic_cast<MirrorStream*>(s)) { s = mir->inner(); continue; }
        if (auto* sh = dynamic_cast<SharedStream*>(s)) { s = sh->inner(); continue; }
        if (auto* tee = dynamic_cast<TeeStream*>(s)) { s = tee->inner(); continue; }
        if (auto* tap = dynamic_cast<AgentTap*>(s)) { s = tap->inner(); continue; }
        return nullptr;
    }
    return nullptr;
}

} // namespace altair
