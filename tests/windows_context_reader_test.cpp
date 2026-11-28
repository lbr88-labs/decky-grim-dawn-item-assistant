#include <Windows.h>
#include "LiveContextReader.h"
#include <cassert>
#include <iostream>

int main() {
    // Never load Game.dll: this executable proves the candidate fails closed
    // outside a game and never resolves a game from a filesystem search path.
    assert(GetModuleHandleW(L"Game.dll") == nullptr);
    SetEnvironmentVariableW(L"GDIA_LIVE_CONTEXT_PROBE", L"1");
    LiveContextInitialize();
    LiveContextTick(nullptr);
    gdia::live::Request request;
    request.verb = gdia::live::Verb::Discover;
    assert(LiveContextDispatch(request).error == gdia::live::Error::NotReady);
    assert(GetModuleHandleW(L"Game.dll") == nullptr);
    std::cout << "Windows context adapter: unavailable game fails closed\n";
}
