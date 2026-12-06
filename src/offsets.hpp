// offsets.hpp - data model for config.json (pointer chains, patterns, ESP/spawn layout).
// All game-build-specific numbers live in config.json, never in code, so a game patch only
// requires editing that file.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace tlou {

// UI notification callback: (message, success?)
using NotifyFn = std::function<void(const std::string&, bool)>;

// addr = moduleBase + base; then for each offset: addr = *(uint64*)addr + offset.
struct PointerChain {
    uint64_t              base = 0;
    std::vector<uint64_t> offsets;
    bool IsSet() const { return base != 0 || !offsets.empty(); }
};

enum class DataType { I32, F32, U8 };

struct CheatConfig {
    std::string kind;                  // "freeze" | "patch" | "value"
    DataType    type = DataType::I32;
    double      value = 0.0;           // freeze value
    double      min = 0.0, max = 999.0, step = 1.0;  // adjusters
    PointerChain target;               // freeze / value
    std::string  pattern;              // patch: AOB signature
    int64_t      patchOffset = 0;      // patch: bytes after match start
    std::vector<uint8_t> original, patched;

    bool Configured() const;
};

struct WeaponEntry {
    std::string name;
    std::string category;
    int64_t     id = 0;                // 0 = unknown / not configured
};

struct EspConfig {
    PointerChain entityArray, entityCount, viewMatrix;
    uint32_t maxEntities = 256;
    uint64_t posOffset = 0, typeOffset = 0, healthOffset = 0;
    DataType typeType = DataType::I32;
    std::vector<int64_t> infectedTypes, humanTypes;
    bool  columnMajor = false;
    float entityHeight = 1.8f;
    bool IsSet() const {
        return entityArray.IsSet() && viewMatrix.IsSet() && posOffset != 0 &&
               (!infectedTypes.empty() || !humanTypes.empty());
    }
};

struct PlayerConfig {
    PointerChain position, forward, yaw;
};

struct SpawnConfig {
    bool         enabled = false;
    uint64_t     functionRva = 0;
    PointerChain giveSlot;
    DataType     giveType = DataType::I32;
    float        defaultDistance = 2.0f;
};

struct Config {
    std::string processName = "tlou-i.exe";
    int   upAxis = 2;                  // 1 = Y-up, 2 = Z-up
    float unitScale = 1.0f;            // world units per metre
    std::unordered_map<std::string, CheatConfig> cheats;
    EspConfig    esp;
    PlayerConfig player;
    SpawnConfig  spawn;
    std::vector<WeaponEntry> weapons;

    const CheatConfig* Find(const std::string& id) const {
        auto it = cheats.find(id);
        return it == cheats.end() ? nullptr : &it->second;
    }
};

// Parse config.json ('//' comments allowed). Returns false and fills `error` on failure.
bool LoadConfig(const std::string& path, Config& out, std::string& error);

// "48 8B 05" -> bytes. Returns false on malformed input.
bool ParseBytes(const std::string& text, std::vector<uint8_t>& out);

}  // namespace tlou
