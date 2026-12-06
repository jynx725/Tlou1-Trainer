// spawner.hpp - "Give / Equip" and "Drop in front of player" for the Weapon Menu (Alt+G).
#pragma once
#include <vector>

#include "offsets.hpp"
#include "process.hpp"

namespace tlou {

class Spawner {
public:
    Spawner(Process& proc, const Config& cfg) : proc_(proc), cfg_(cfg) {}

    void SetNotify(NotifyFn fn) { notify_ = std::move(fn); }
    const std::vector<WeaponEntry>& Weapons() const { return cfg_.weapons; }
    float DefaultDistance() const { return cfg_.spawn.defaultDistance; }

    bool CanGive() const { return cfg_.spawn.giveSlot.IsSet(); }
    bool CanSpawn() const { return cfg_.spawn.enabled && cfg_.spawn.functionRva != 0; }

    // Writes the weapon id into the configured loadout slot.
    bool Give(const WeaponEntry& w);

    // Computes player position + forward * distanceMetres and calls the configured game
    // function with (weaponId, float[4]{x,y,z,1}).
    bool SpawnInFront(const WeaponEntry& w, float distanceMetres);

private:
    void Say(const std::string& m, bool ok) const { if (notify_) notify_(m, ok); }

    Process&      proc_;
    const Config& cfg_;
    NotifyFn      notify_;
};

}  // namespace tlou
