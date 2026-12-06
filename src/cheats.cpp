#include "cheats.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tlou {
namespace {

bool ReadTyped(const Process& p, uintptr_t a, DataType t, double& out) {
    switch (t) {
        case DataType::I32: { int32_t v; if (!p.Read(a, v)) return false; out = v; return true; }
        case DataType::F32: { float v; if (!p.Read(a, v) || !std::isfinite(v)) return false; out = v; return true; }
        case DataType::U8:  { uint8_t v; if (!p.Read(a, v)) return false; out = v; return true; }
    }
    return false;
}

bool WriteTyped(const Process& p, uintptr_t a, DataType t, double v) {
    if (!std::isfinite(v)) return false;
    switch (t) {
        case DataType::I32: return p.Write(a, static_cast<int32_t>(std::clamp(v, -2147483648.0, 2147483647.0)));
        case DataType::F32: return p.Write(a, static_cast<float>(v));
        case DataType::U8:  return p.Write(a, static_cast<uint8_t>(std::clamp(v, 0.0, 255.0)));
    }
    return false;
}

Hotkey K(int vk, bool ctrl = false, bool shift = false, bool alt = false) {
    return Hotkey{vk, ctrl, shift, alt};
}

}  // namespace

// ---------------------------------------------------------------- Hotkey ------------------

std::string Hotkey::ToString() const {
    if (!IsSet()) return "-";
    std::string s;
    if (ctrl) s += "Ctrl+";
    if (shift) s += "Shift+";
    if (alt) s += "Alt+";
    char buf[24];
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { std::snprintf(buf, sizeof buf, "Numpad %d", vk - VK_NUMPAD0); s += buf; }
    else if (vk == VK_DECIMAL) s += "Decimal";
    else if (vk == VK_ADD) s += "Numpad +";
    else if (vk == VK_SUBTRACT) s += "Numpad -";
    else if (vk >= VK_F1 && vk <= VK_F24) { std::snprintf(buf, sizeof buf, "F%d", vk - VK_F1 + 1); s += buf; }
    else if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) s += static_cast<char>(vk);
    else { std::snprintf(buf, sizeof buf, "VK 0x%02X", vk); s += buf; }
    return s;
}

bool HotkeyDown(const Hotkey& h) {
    if (!h.IsSet() || !KeyDown(h.vk)) return false;
    return KeyDown(VK_CONTROL) == h.ctrl && KeyDown(VK_SHIFT) == h.shift && KeyDown(VK_MENU) == h.alt;
}

bool HotkeyPoller::Edge(int slot, const Hotkey& hk, bool allowed) {
    const bool down = allowed && HotkeyDown(hk);
    bool& prev = prev_[slot];
    const bool fire = down && !prev;
    prev = down;
    return fire;
}

// ---------------------------------------------------------------- Engine ------------------

CheatEngine::CheatEngine(Process& proc, const Config& cfg) : proc_(proc), cfg_(cfg) {
    BuildDefs();
    for (const auto& d : defs_) {
        CheatState& st = states_[d.id];
        st.slider = (d.kind == CheatKind::SliderToggle) ? 2.0f : 1.0f;
    }
    // Default quick-controls (the user can pin/unpin anything from the UI).
    for (const char* id : {"unlimited_ammo", "ignore_crafting", "edit_parts"}) states_[id].pinned = true;
}

void CheatEngine::BuildDefs() {
    auto add = [&](const char* id, const char* label, Category cat, CheatKind kind, Hotkey k,
                   Hotkey kd, const char* note) {
        CheatDef d;
        d.id = id; d.label = label; d.category = cat; d.kind = kind;
        d.key = k; d.keyDec = kd; d.note = note;
        defs_.push_back(std::move(d));
    };
    auto np = [](int n, bool c = false, bool s = false, bool a = false) { return K(VK_NUMPAD0 + n, c, s, a); };

    const Category P = Category::Player, I = Category::Inventory, E = Category::Enemies;
    const CheatKind T = CheatKind::Toggle, A = CheatKind::Adjust, S = CheatKind::SliderToggle;
    const Hotkey none;

    // Player
    add("god_mode",             "God Mode / Ignore Hits",        P, T, np(1), none, "");
    add("unlimited_health",     "Unlimited Health",              P, T, np(2), none, "");
    add("unlimited_stamina",    "Unlimited Stamina",             P, T, np(3), none, "");
    add("unlimited_ammo",       "Unlimited Ammo",                P, T, np(4), none, "");
    add("no_reload",            "No Reload",                     P, T, np(5), none, "");
    add("flame_no_refill",      "[Flamethrower] No Refill",      P, T, np(6), none, "");
    add("super_sensitivity",    "Super Sensitivity",             P, T, np(7), none, "");
    add("no_recoil",            "No Recoil",                     P, T, np(8), none, "");
    add("rapid_fire",           "Rapid Fire",                    P, T, np(9), none, "");
    add("unlimited_blades",     "Unlimited Blades / Shivs",      P, T, np(0), none, "");
    add("unlimited_durability", "Unlimited Weapon Durability",   P, T, K(VK_DECIMAL), none, "");
    add("defense_mult",         "Defense Multiplier",            P, S, K(VK_ADD), K(VK_ADD, true), "");
    defs_.back().sMin = 0.5f; defs_.back().sMax = 10.f; defs_.back().sStep = 0.5f;

    // Inventory
    add("unlimited_kits",       "Unlimited Health Kits",         I, T, np(1, true), none, "");
    add("unlimited_throwables", "Unlimited Throwables",          I, T, np(2, true), none, "");
    add("ignore_crafting",      "Ignore Crafting Requirements",  I, T, K(VK_F1), none,
        "Activate, then open the crafting menu");
    add("edit_supplements",     "Edit Supplements (Skill Points)", I, A, K(VK_F2), K(VK_F2, false, true), "");
    add("edit_parts",           "Edit Parts",                    I, A, K(VK_F3), K(VK_F3, false, true), "");
    add("edit_alcohol",         "Edit Alcohol",                  I, A, K(VK_F4), K(VK_F4, false, true), "");
    add("edit_rags",            "Edit Rags",                     I, A, K(VK_F5), K(VK_F5, false, true), "");
    add("edit_sugar",           "Edit Sugar",                    I, A, K(VK_F6), K(VK_F6, false, true), "");
    add("edit_explosives",      "Edit Explosives",               I, A, K(VK_F7), K(VK_F7, false, true), "");
    add("edit_binding",         "Edit Binding",                  I, A, K(VK_F8), K(VK_F8, false, true), "");
    add("edit_blades",          "Edit Blades",                   I, A, K(VK_F9), K(VK_F9, false, true), "");

    // Enemies
    add("one_hit_kill",         "Super Damage / One-Hit Kill",   E, T, np(3, true), none, "");
    add("damage_mult",          "Damage Multiplier",             E, S, np(4, false, false, true), np(4, true), "");
    defs_.back().sMin = 1.f; defs_.back().sMax = 20.f; defs_.back().sStep = 1.f;
}

const CheatDef* CheatEngine::FindDef(const std::string& id) const {
    for (const auto& d : defs_) if (d.id == id) return &d;
    return nullptr;
}

bool CheatEngine::IsConfigured(const std::string& id) const {
    const CheatConfig* c = cfg_.Find(id);
    return c && c->Configured();
}

int CheatEngine::ActiveCount() const {
    int n = 0;
    for (const auto& kv : states_) if (kv.second.enabled) ++n;
    return n;
}

int CheatEngine::ConfiguredCount() const {
    int n = 0;
    for (const auto& d : defs_) if (IsConfigured(d.id)) ++n;
    return n;
}

bool CheatEngine::ApplyPatch(const CheatConfig& cfg, CheatState& st) {
    if (st.patchAddr == 0) {
        uintptr_t hit = 0;
        if (!proc_.ScanPattern(cfg.pattern, hit)) { st.status = "Pattern not found (game patched?)"; return false; }
        st.patchAddr = static_cast<uintptr_t>(static_cast<int64_t>(hit) + cfg.patchOffset);
    }
    std::vector<uint8_t> cur(cfg.original.size());
    if (!proc_.ReadRaw(st.patchAddr, cur.data(), cur.size())) { st.status = "Cannot read code"; st.patchAddr = 0; return false; }
    if (cur == cfg.patched) { st.applied = true; st.status = "Active"; return true; }
    if (cur != cfg.original) {     // never write over bytes we do not recognise
        st.status = "Bytes differ from 'original' (game patched?)";
        st.patchAddr = 0;
        return false;
    }
    if (!proc_.WriteCode(st.patchAddr, cfg.patched.data(), cfg.patched.size())) { st.status = "Write failed"; return false; }
    st.applied = true;
    st.status = "Active";
    return true;
}

void CheatEngine::RemovePatch(const CheatConfig& cfg, CheatState& st) {
    if (st.applied && st.patchAddr && proc_.IsAttached())
        proc_.WriteCode(st.patchAddr, cfg.original.data(), cfg.original.size());
    st.applied = false;
}

void CheatEngine::RefreshValue(const CheatConfig& cfg, CheatState& st) {
    uintptr_t a = 0;
    double v = 0;
    if (proc_.ResolveChain(cfg.target, a) && ReadTyped(proc_, a, cfg.type, v)) {
        st.current = static_cast<int64_t>(v);
        st.currentValid = true;
    } else {
        st.currentValid = false;
    }
}

void CheatEngine::Toggle(const std::string& id) {
    const CheatDef* d = FindDef(id);
    if (!d || d->kind == CheatKind::Adjust) return;
    CheatState& st = states_[id];
    const CheatConfig* cfg = cfg_.Find(id);

    if (!st.enabled) {
        if (!cfg || !cfg->Configured()) { Say(d->label + ": no offset in config.json", false); return; }
        if (!proc_.IsAttached()) { Say("Game not running", false); return; }
        if (cfg->kind == "patch") {
            st.lastAttempt = GetTickCount64();
            if (!ApplyPatch(*cfg, st)) { Say(d->label + ": " + st.status, false); return; }
        }
        st.enabled = true;
        Say(d->label + ": ON", true);
    } else {
        if (cfg && cfg->kind == "patch") RemovePatch(*cfg, st);
        st.enabled = false;
        st.status.clear();
        Say(d->label + ": OFF", true);
    }
}

void CheatEngine::DisableAll() {
    for (const auto& d : defs_)
        if (d.kind != CheatKind::Adjust && states_[d.id].enabled) Toggle(d.id);
}

void CheatEngine::Adjust(const std::string& id, int dir) {
    const CheatDef* d = FindDef(id);
    if (!d) return;
    CheatState& st = states_[id];

    if (d->kind == CheatKind::SliderToggle) {
        st.slider = std::clamp(st.slider + dir * d->sStep, d->sMin, d->sMax);
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s: %.1fx", d->label.c_str(), st.slider);
        Say(buf, true);
        return;
    }
    if (d->kind != CheatKind::Adjust) return;

    const CheatConfig* cfg = cfg_.Find(id);
    if (!cfg || !cfg->Configured()) { Say(d->label + ": no offset in config.json", false); return; }
    uintptr_t a = 0;
    double cur = 0;
    if (!proc_.ResolveChain(cfg->target, a) || !ReadTyped(proc_, a, cfg->type, cur)) {
        Say(d->label + ": waiting for game data", false);
        return;
    }
    const double nv = std::clamp(cur + dir * cfg->step, cfg->min, cfg->max);
    if (!WriteTyped(proc_, a, cfg->type, nv)) { Say(d->label + ": write failed", false); return; }
    st.current = static_cast<int64_t>(nv);
    st.currentValid = true;
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s: %lld", d->label.c_str(), static_cast<long long>(nv));
    Say(buf, true);
}

void CheatEngine::SetSlider(const std::string& id, float v) {
    const CheatDef* d = FindDef(id);
    if (d && d->kind == CheatKind::SliderToggle) states_[id].slider = std::clamp(v, d->sMin, d->sMax);
}

void CheatEngine::PollHotkeys(bool allowed) {
    int slot = 0;
    for (const auto& d : defs_) {
        const bool a = poller_.Edge(slot, d.key, allowed);
        const bool b = d.keyDec.IsSet() && poller_.Edge(slot + 1, d.keyDec, allowed);
        slot += 2;
        if (d.kind == CheatKind::Toggle) {
            if (a) Toggle(d.id);
        } else {
            if (a) Adjust(d.id, +1);
            if (b) Adjust(d.id, -1);
        }
    }
}

void CheatEngine::Tick() {
    const ULONGLONG now = GetTickCount64();
    if (now - lastTick_ < 20) return;
    lastTick_ = now;
    if (!proc_.IsAttached()) return;

    for (const auto& d : defs_) {
        CheatState& st = states_[d.id];
        const CheatConfig* cfg = cfg_.Find(d.id);

        if (d.kind == CheatKind::Adjust) {          // live value readout for the UI
            if (cfg && cfg->Configured() && now - st.lastRefresh >= 250) {
                st.lastRefresh = now;
                RefreshValue(*cfg, st);
            }
            continue;
        }
        if (!st.enabled) continue;
        if (!cfg || !cfg->Configured()) { st.status = "No offset in config.json"; continue; }

        if (cfg->kind == "patch") {
            // Re-apply (e.g. after a game restart) at most every 5 s: scanning is not free.
            if (!st.applied && now - st.lastAttempt >= 5000) {
                st.lastAttempt = now;
                ApplyPatch(*cfg, st);
            }
        } else {
            uintptr_t a = 0;
            const double v = (d.kind == CheatKind::SliderToggle) ? st.slider : cfg->value;
            // Invalid pointer (loading screen, cutscene...) -> pause quietly and resume later.
            if (proc_.ResolveChain(cfg->target, a) && WriteTyped(proc_, a, cfg->type, v))
                st.status = "Active";
            else
                st.status = "Waiting for game data...";
        }
    }
}

void CheatEngine::OnDetach() {
    for (auto& kv : states_) {
        kv.second.applied = false;
        kv.second.patchAddr = 0;
        kv.second.currentValid = false;
        kv.second.status.clear();
    }
}

void CheatEngine::RestoreAll() {
    for (const auto& d : defs_) {
        const CheatConfig* cfg = cfg_.Find(d.id);
        if (cfg && cfg->kind == "patch") RemovePatch(*cfg, states_[d.id]);
    }
}

}  // namespace tlou
