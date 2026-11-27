#pragma once
#include "LiveIntegrationCore.h"

// Initialization runs on IA's existing worker after DllMain releases loader lock.
void LiveContextInitialize();
// Observation and typed dispatch are confined to the existing game Update seam.
void LiveContextTick(void* gameEngine);
gdia::live::Result LiveContextDispatch(const gdia::live::Request& request);
