// esp.hpp - Infected / Human highlight (Alt+E). Reads entities from game memory (layout comes
// from config.json -> "esp") and draws glow boxes + labels with ImGui.
#pragma once
#include <vector>

#include "imgui.h"
#include "offsets.hpp"
#include "process.hpp"

namespace tlou {

struct EspSettings {
    bool   enabled = false;
    bool   showBox = true, showLabel = true, showDistance = true;
    float  maxDistance = 120.f;                       // metres, 0 = unlimited
    float  glow = 0.75f;                              // 0..1
    ImVec4 infectedColor{1.00f, 0.26f, 0.10f, 1.0f};  // crimson / orange
    ImVec4 humanColor{0.10f, 0.90f, 1.00f, 1.0f};     // electric cyan
};

class Esp {
public:
    Esp(Process& proc, const Config& cfg) : proc_(proc), cfg_(cfg) {}

    EspSettings settings;

    bool   Configured() const { return cfg_.esp.IsSet(); }
    size_t Count() const { return entities_.size(); }
    void   Clear() { entities_.clear(); valid_ = false; }

    void Update();                                    // reads game memory (~30 Hz, throttled)
    void Draw(ImDrawList* dl, ImVec2 screen) const;   // call every frame

private:
    struct Entity {
        float pos[3];
        bool  infected;
        float distance;                               // metres, <0 = unknown
    };
    bool WorldToScreen(const float p[3], ImVec2 screen, ImVec2& out) const;

    Process&      proc_;
    const Config& cfg_;
    std::vector<Entity> entities_;
    float     matrix_[16] = {};
    bool      valid_ = false;
    ULONGLONG lastUpdate_ = 0;
};

}  // namespace tlou
