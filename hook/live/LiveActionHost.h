#pragma once
#include "LiveIntegrationCore.h"
#include <string>

namespace gdia { namespace live {
class ActionHost final:public CommandExecutor {
public:
    ActionHost();~ActionHost() override;
    void Initialize(void* (*gameEngine)(),void* (*player)(),void* (*resolveObject)(std::uint32_t));
    bool Available(const std::string& action) const override;
    CommandReply Invoke(const CommandInvocation& value) override;
private:struct State;State* state_;
};
} }
