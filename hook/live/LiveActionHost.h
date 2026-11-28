#pragma once
#include "LiveIntegrationCore.h"
#include <string>

namespace gdia { namespace live {
using ResolveItemCallback=bool (*)(const char*,const char*,std::uint32_t*,void**);
class ActionHost final:public CommandExecutor {
public:
    ActionHost();~ActionHost() override;
    void Initialize(ResolveItemCallback resolveItem,void* (*gameEngine)(),void* (*player)());
    bool Available(const std::string& action) const override;
    CommandReply Invoke(const CommandInvocation& value) override;
private:struct State;State* state_;
};
} }
