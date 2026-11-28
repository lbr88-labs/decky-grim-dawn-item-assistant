#pragma once
#include "LiveReadWire.h"
bool LiveReadPumpInitialize(const std::string& session,const std::array<std::string,5>& hashes);
void LiveReadPumpPoll();
void LiveReadPumpTick(const std::string& characterId);
