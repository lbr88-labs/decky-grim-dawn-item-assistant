#pragma once
#include "LiveIntegrationCore.h"
#include <cstring>

namespace gdia { namespace live {

// Exact on-disk Game.dll from Steam app 219990, playtest build 26655545.
// No offset-only fallback: a different build needs independent qualification.
inline bool MatchContextBuild(const std::string& sha256, std::uint32_t timestamp,
                              std::uint32_t imageSize) {
    return sha256 == "4e259d4f44d11b25086a975881f2a02c16b76c079a4cb3a3496b69b3bc7aa6f3" &&
        timestamp == 0x6af774a6 && imageSize == 0xae5000;
}
inline bool MatchContextEngine(const std::string& sha256, std::uint32_t timestamp,
                              std::uint32_t imageSize) {
    return sha256 == "b0881e4e2f7bc689871cca2310adb589b35731972412561fe59d05b1cf20b63c" &&
        timestamp == 0x6af7742e && imageSize == 0x450000;
}

enum class ContextExport { Loading, Online, MainPlayer };
inline bool MatchContextSignature(ContextExport symbol, std::uint32_t rva,
                                  const unsigned char* code, std::size_t size) {
    static const unsigned char loading[] = {0x0f,0xb6,0x81,0x48,0x6d,0x03,0x00,0xc3};
    static const unsigned char online[] = {0x0f,0xb6,0x41,0x34,0xc3};
    static const unsigned char mainPlayer[] = {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,
        0xd9,0x48,0x8b,0x89,0xf8,0x40,0x00,0x00,0x48,0x8b,0x01,0xff,0x50,0x18,
        0x83,0x78,0x10,0x00,0x74,0x5e};
    const unsigned char* expected = nullptr;
    std::size_t length = 0;
    std::uint32_t expectedRva = 0;
    switch (symbol) {
    case ContextExport::Loading: expected = loading; length = sizeof loading; expectedRva = 0x2c2b30; break;
    case ContextExport::Online: expected = online; length = sizeof online; expectedRva = 0x2f6110; break;
    case ContextExport::MainPlayer: expected = mainPlayer; length = sizeof mainPlayer; expectedRva = 0x2eb420; break;
    default: return false;
    }
    return code && rva == expectedRva && size >= length && std::memcmp(code, expected, length) == 0;
}

// Thread-confined observation state. playerKey never leaves this object; it only
// detects lifecycle changes. Snapshots contain the boolean and Core generation.
class ContextTracker {
public:
    void Observe(bool enginePresent, bool loading, bool online, std::uintptr_t playerKey,
                 std::int64_t now) {
        const bool alive = enginePresent && !loading && online && playerKey != 0;
        const std::uintptr_t key = alive ? playerKey : 0;
        if (observed_ && (loaded_ != alive || player_ != key)) ++generation_;
        observed_ = true; loaded_ = alive; player_ = key; captured_ = now;
    }
    void Invalidate() {
        if (observed_) ++generation_;
        observed_ = false; player_ = 0; loaded_ = false;
    }
    bool Read(std::int64_t now, Context& out) const {
        if (!observed_ || now < captured_ || now - captured_ > 2000) return false;
        out.worldLoaded = loaded_;
        return true;
    }
    std::uint64_t Generation() const { return generation_; }
private:
    bool observed_ = false, loaded_ = false;
    std::uintptr_t player_ = 0;
    std::int64_t captured_ = 0;
    std::uint64_t generation_ = 1;
};

} }
