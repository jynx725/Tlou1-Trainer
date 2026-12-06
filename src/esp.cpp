#include "esp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tlou {
namespace {

bool Finite3(const float v[3]) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

bool Contains(const std::vector<int64_t>& v, int64_t x) { return std::find(v.begin(), v.end(), x) != v.end(); }

ImU32 WithAlpha(const ImVec4& c, float a) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, std::clamp(a, 0.f, 1.f)));
}

}  // namespace

void Esp::Update() {
    if (!settings.enabled || !proc_.IsAttached() || !cfg_.esp.IsSet()) { Clear(); return; }
    const ULONGLONG now = GetTickCount64();
    if (now - lastUpdate_ < 33) return;
    lastUpdate_ = now;

    const EspConfig& ec = cfg_.esp;
    uintptr_t addr = 0;

    // 1) view matrix (invalid during loads -> just skip drawing this frame)
    if (!proc_.ResolveChain(ec.viewMatrix, addr) || !proc_.ReadRaw(addr, matrix_, sizeof(matrix_))) { Clear(); return; }
    for (float f : matrix_) if (!std::isfinite(f)) { Clear(); return; }

    // 2) player position (optional: only used for distance)
    float pp[3] = {};
    bool hasPlayer = cfg_.player.position.IsSet() && proc_.ResolveChain(cfg_.player.position, addr) &&
                     proc_.ReadRaw(addr, pp, sizeof(pp)) && Finite3(pp);

    // 3) entity pointer array
    uintptr_t arr = 0;
    if (!proc_.ResolveChain(ec.entityArray, arr)) { Clear(); return; }
    uint32_t count = ec.maxEntities;
    if (ec.entityCount.IsSet()) {
        int32_t c = 0;
        if (proc_.ResolveChain(ec.entityCount, addr) && proc_.Read(addr, c))
            count = static_cast<uint32_t>(std::clamp<int32_t>(c, 0, static_cast<int32_t>(ec.maxEntities)));
        else
            count = 0;
    }
    std::vector<uint64_t> ptrs(count);
    if (count == 0 || !proc_.ReadRaw(arr, ptrs.data(), count * sizeof(uint64_t))) { Clear(); return; }

    std::vector<Entity> out;
    out.reserve(64);
    for (uint64_t p : ptrs) {
        if (!Process::IsPlausible(p)) continue;

        int64_t type = 0;
        if (ec.typeType == DataType::U8) {
            uint8_t t8 = 0;
            if (!proc_.Read(static_cast<uintptr_t>(p + ec.typeOffset), t8)) continue;
            type = t8;
        } else {
            int32_t t32 = 0;
            if (!proc_.Read(static_cast<uintptr_t>(p + ec.typeOffset), t32)) continue;
            type = t32;
        }
        const bool infected = Contains(ec.infectedTypes, type);
        if (!infected && !Contains(ec.humanTypes, type)) continue;

        if (ec.healthOffset) {                       // skip corpses
            float hp = 0;
            if (proc_.Read(static_cast<uintptr_t>(p + ec.healthOffset), hp) && std::isfinite(hp) && hp <= 0.f) continue;
        }

        Entity e{};
        if (!proc_.ReadRaw(static_cast<uintptr_t>(p + ec.posOffset), e.pos, sizeof(e.pos)) || !Finite3(e.pos)) continue;
        e.infected = infected;
        e.distance = -1.f;
        if (hasPlayer) {
            const float dx = e.pos[0] - pp[0], dy = e.pos[1] - pp[1], dz = e.pos[2] - pp[2];
            e.distance = std::sqrt(dx * dx + dy * dy + dz * dz) / cfg_.unitScale;
            if (settings.maxDistance > 0.f && e.distance > settings.maxDistance) continue;
        }
        out.push_back(e);
    }
    entities_ = std::move(out);
    valid_ = true;
}

bool Esp::WorldToScreen(const float p[3], ImVec2 screen, ImVec2& out) const {
    const bool cm = cfg_.esp.columnMajor;
    auto m = [&](int r, int c) { return cm ? matrix_[c * 4 + r] : matrix_[r * 4 + c]; };
    const float w = m(3, 0) * p[0] + m(3, 1) * p[1] + m(3, 2) * p[2] + m(3, 3);
    if (w < 0.001f) return false;                      // behind the camera
    const float cx = (m(0, 0) * p[0] + m(0, 1) * p[1] + m(0, 2) * p[2] + m(0, 3)) / w;
    const float cy = (m(1, 0) * p[0] + m(1, 1) * p[1] + m(1, 2) * p[2] + m(1, 3)) / w;
    out.x = screen.x * 0.5f * (1.f + cx);
    out.y = screen.y * 0.5f * (1.f - cy);
    return std::isfinite(out.x) && std::isfinite(out.y);
}

void Esp::Draw(ImDrawList* dl, ImVec2 screen) const {
    if (!settings.enabled || !valid_ || !dl) return;
    const float t = static_cast<float>(ImGui::GetTime());
    const float pulse = 0.78f + 0.22f * std::sin(t * 4.0f);

    for (const Entity& e : entities_) {
        float head[3] = {e.pos[0], e.pos[1], e.pos[2]};
        head[cfg_.upAxis] += cfg_.esp.entityHeight * cfg_.unitScale;

        ImVec2 feet, top;
        if (!WorldToScreen(e.pos, screen, feet) || !WorldToScreen(head, screen, top)) continue;
        const float h = feet.y - top.y;
        if (h < 4.f || h > screen.y * 2.f) continue;
        const float w = h * 0.45f;
        const float cx = (feet.x + top.x) * 0.5f;
        if (cx < -w || cx > screen.x + w) continue;

        const ImVec4& col = e.infected ? settings.infectedColor : settings.humanColor;
        const ImVec2 mn(cx - w * 0.5f, top.y), mx(cx + w * 0.5f, feet.y);

        if (settings.showBox) {
            // Layered translucent outlines fake a soft glow; the thin bright core stays crisp.
            dl->AddRectFilled(mn, mx, WithAlpha(col, 0.07f * settings.glow * pulse), 4.f);
            for (int i = 4; i >= 1; --i) {
                const float a = settings.glow * pulse * (0.50f - 0.10f * i);
                dl->AddRect(mn - ImVec2((float)i, (float)i), mx + ImVec2((float)i, (float)i),
                            WithAlpha(col, a), 4.f + i, 0, 1.0f + i * 1.6f);
            }
            dl->AddRect(mn, mx, WithAlpha(col, 1.f), 4.f, 0, 1.5f);
        }
        if (settings.showLabel || settings.showDistance) {
            char buf[64];
            const char* name = e.infected ? "INFECTED" : "HUMAN";
            if (settings.showLabel && settings.showDistance && e.distance >= 0.f) std::snprintf(buf, sizeof buf, "%s  %.0fm", name, e.distance);
            else if (settings.showLabel) std::snprintf(buf, sizeof buf, "%s", name);
            else if (e.distance >= 0.f) std::snprintf(buf, sizeof buf, "%.0fm", e.distance);
            else continue;
            const ImVec2 ts = ImGui::CalcTextSize(buf);
            const ImVec2 p(cx - ts.x * 0.5f, top.y - ts.y - 6.f);
            dl->AddRectFilled(p - ImVec2(5, 2), p + ts + ImVec2(5, 2), IM_COL32(8, 10, 14, 170), 6.f);
            dl->AddText(p, WithAlpha(col, 1.f), buf);
        }
    }
}

}  // namespace tlou
