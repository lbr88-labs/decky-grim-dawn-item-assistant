#include "LiveIntegrationCore.h"

// Deliberately dormant: no game build, symbols, thread seam or transport is qualified.
// Compiling this unit proves compatibility with the pinned hook toolchain only.
// A future adapter must own the GUID session and call Core on the game thread.
namespace gdia { namespace live {
Core MakeUnavailableCore(const std::string& session) {
    return Core(session, false, nullptr);
}
} }
