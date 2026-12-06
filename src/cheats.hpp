// cheats.hpp - cheat catalogue, per-cheat state, hotkeys and the write engine.
#pragma once
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "offsets.hpp"
#include "process.hpp"

namespace tlou {

struct Hotkey {
    int  vk = 0;
    bool ctrl = false, shift = false, alt = false;
    bool IsSet() const { return vk != 0; }
    std::string ToString() const;
};

inline bool KeyDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

// True when `h.vk` is down and the Ctrl/Shift/Alt state matches EXACTLY
// (so Numpad 4, Alt+Numpad 4 and Ctrl+Numpad 4 never trigger each other).
bool HotkeyDown(const Hotkey& h);

// Edge-detecting poller: fires once per key press, never while a key is held.
class HotkeyPoller {
public:
    bool Edge(int slot, const Hotkey& hk, bool allowed);
    void Hold(int slot) { prev_[slot] = true; }   // swallow a currently-held combo
private:
    std::unordered_map<int, bool> prev_;
};

enum class CheatKind { Toggle, Adjust, SliderToggle };
enum class Category { Player, Inventory, Enemies };

struct CheatDef {
    std::string id, label, note;
    Category    category = Category::Player;
    CheatKind   kind = CheatKind::Toggle;
    Hotkey      key;                    // toggle, or "increase"
    Hotkey      keyDec;                 // "decrease" (Adjust / SliderToggle)
    float       sMin = 0.f, sMax = 1.f, sStep = 0.1f;   // SliderToggle range
};

struct CheatState {
    bool        enabled = false;
    bool        pinned = false;
    bool        applied = false;        // patch currently written
    float       slider = 1.f;
    int64_t     current = 0;            // Adjust: last value read
    bool        currentValid = false;
    std::string status;
    uintptr_t   patchAddr = 0;
    ULONGLONG   lastAttempt = 0, lastRefresh = 0;
};

class CheatEngine {
public:
    CheatEngine(Process& proc, const Config& cfg);

    void SetNotify(NotifyFn fn) { notify_ = std::move(fn); }
    const std::vector<CheatDef>& Defs() const { return defs_; }
    CheatState& State(const std::string& id) { return states_[id]; }
    bool IsConfigured(const std::string& id) const;
    int  ActiveCount() const;
    int  ConfiguredCount() const;

    void Toggle(const std::string& id);
    void Adjust(const std::string& id, int dir);     // dir = +1 / -1
    void SetSlider(const std::string& id, float v);
    void DisableAll();

    void PollHotkeys(bool inputAllowed);
    void Tick();                                     // call every frame; self-throttled (20 ms)
    void OnDetach();                                 // game closed: forget patch addresses
    void RestoreAll();                               // restore all patched code (exit)

private:
    void BuildDefs();
    const CheatDef* FindDef(const std::string& id) const;
    bool ApplyPatch(const CheatConfig& cfg, CheatState& st);
    void RemovePatch(const CheatConfig& cfg, CheatState& st);
    void RefreshValue(const CheatConfig& cfg, CheatState& st);
    void Say(const std::string& msg, bool ok) const { if (notify_) notify_(msg, ok); }

    Process&      proc_;
    const Config& cfg_;
    std::vector<CheatDef> defs_;
    std::unordered_map<std::string, CheatState> states_;
    HotkeyPoller  poller_;
    NotifyFn      notify_;
    ULONGLONG     lastTick_ = 0;
};

}  // namespace tlou
