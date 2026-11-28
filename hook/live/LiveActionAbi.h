#pragma once
#include <cstddef>
#include <cstdint>
#ifdef _WIN32
#define GDIA_ACTION_CALL __stdcall
#else
#define GDIA_ACTION_CALL
#endif

extern "C" {
struct GdiaActionHostV1 {
    std::uint32_t size,abiVersion;
    void* (GDIA_ACTION_CALL *resolveExport)(const wchar_t* module,const char* symbol);
    bool (GDIA_ACTION_CALL *resolveItem)(const char* opaqueId,const char* fingerprint,
                                        std::uint32_t* internalId,void** object);
    void* (GDIA_ACTION_CALL *gameEngine)();
    void* (GDIA_ACTION_CALL *player)();
};
typedef int (GDIA_ACTION_CALL *GdiaInvokeActionV1)(const char* payload,std::uint32_t payloadBytes,
                                                   char* response,std::uint32_t responseCapacity);
struct GdiaActionV1 { const char* name;GdiaInvokeActionV1 invoke; };
struct GdiaActionModuleV1 {
    std::uint32_t size,abiVersion;const char* moduleId;
    std::uint32_t actionCount;const GdiaActionV1* actions;
    void (GDIA_ACTION_CALL *shutdown)();
};
typedef const GdiaActionModuleV1* (GDIA_ACTION_CALL *GdiaGetActionModuleV1)(const GdiaActionHostV1* host);
}
