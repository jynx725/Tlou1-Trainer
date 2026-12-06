#include "spawner.hpp"

#include <algorithm>
#include <cmath>

namespace tlou {
namespace {
bool Finite3(const float v[3]) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }
}  // namespace

bool Spawner::Give(const WeaponEntry& w) {
    if (!proc_.IsAttached()) { Say("Game not running", false); return false; }
    if (w.id == 0) { Say(w.name + ": no weapon id in config.json", false); return false; }
    if (!cfg_.spawn.giveSlot.IsSet()) { Say("Give: 'spawn.giveSlot' not configured", false); return false; }

    uintptr_t a = 0;
    if (!proc_.ResolveChain(cfg_.spawn.giveSlot, a)) { Say("Give: loadout not available right now", false); return false; }

    bool ok = false;
    switch (cfg_.spawn.giveType) {
        case DataType::I32: ok = proc_.Write(a, static_cast<int32_t>(w.id)); break;
        case DataType::U8:  ok = proc_.Write(a, static_cast<uint8_t>(w.id)); break;
        case DataType::F32: ok = proc_.Write(a, static_cast<float>(w.id)); break;
    }
    Say(ok ? ("Gave " + w.name) : ("Give " + w.name + " failed"), ok);
    return ok;
}

bool Spawner::SpawnInFront(const WeaponEntry& w, float distanceMetres) {
    if (!proc_.IsAttached()) { Say("Game not running", false); return false; }
    if (!CanSpawn()) { Say("Spawn not configured (spawn.enabled / functionRva)", false); return false; }
    if (w.id == 0) { Say(w.name + ": no weapon id in config.json", false); return false; }

    // Player position
    float pos[3] = {};
    uintptr_t a = 0;
    if (!proc_.ResolveChain(cfg_.player.position, a) || !proc_.ReadRaw(a, pos, sizeof(pos)) || !Finite3(pos)) {
        Say("Spawn: player position unavailable", false);
        return false;
    }

    // Forward vector: explicit look vector if configured, otherwise derived from yaw (radians).
    float fwd[3] = {};
    if (cfg_.player.forward.IsSet()) {
        if (!proc_.ResolveChain(cfg_.player.forward, a) || !proc_.ReadRaw(a, fwd, sizeof(fwd)) || !Finite3(fwd)) {
            Say("Spawn: look direction unavailable", false);
            return false;
        }
    } else if (cfg_.player.yaw.IsSet()) {
        float yaw = 0;
        if (!proc_.ResolveChain(cfg_.player.yaw, a) || !proc_.Read(a, yaw) || !std::isfinite(yaw)) {
            Say("Spawn: player yaw unavailable", false);
            return false;
        }
        if (cfg_.upAxis == 2) { fwd[0] = std::cos(yaw); fwd[1] = std::sin(yaw); }   // Z-up: ground = XY
        else                  { fwd[0] = std::cos(yaw); fwd[2] = std::sin(yaw); }   // Y-up: ground = XZ
    } else {
        Say("Spawn: configure player.forward or player.yaw", false);
        return false;
    }

    fwd[cfg_.upAxis] = 0.f;                                // keep the drop on the ground plane
    const float len = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
    if (!(len > 0.001f)) { Say("Spawn: invalid look direction", false); return false; }

    const float dist = std::clamp(distanceMetres, 0.5f, 10.f) * cfg_.unitScale;
    float blob[4] = {pos[0] + fwd[0] / len * dist, pos[1] + fwd[1] / len * dist,
                     pos[2] + fwd[2] / len * dist, 1.f};

    const bool ok = proc_.CallRemote(proc_.Base() + static_cast<uintptr_t>(cfg_.spawn.functionRva),
                                     static_cast<uint64_t>(w.id), blob, sizeof(blob), 3000);
    Say(ok ? ("Dropped " + w.name + " in front of you") : ("Spawn " + w.name + " failed"), ok);
    return ok;
}

}  // namespace tlou
