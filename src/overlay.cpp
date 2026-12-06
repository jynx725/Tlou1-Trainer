#include "overlay.hpp"

#include <dwmapi.h>
#include <dxgi.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

// Declared (but compiled out) in imgui_impl_win32.h, so declare it ourselves.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace tlou {
namespace {

// ---------------------------------------------------------------- small helpers -----------

ImVec4 Accent(float a = 1.f) { return ImVec4(0.22f, 0.78f, 1.00f, a); }
ImVec4 Amber(float a = 1.f) { return ImVec4(1.00f, 0.72f, 0.26f, a); }
ImVec4 Green(float a = 1.f) { return ImVec4(0.30f, 0.90f, 0.55f, a); }

// NOTE: ImDrawList calls ignore style alpha, so every custom-drawn colour goes through
// GetColorU32(), which multiplies in the window fade (needed for the open/close animation).
ImU32 Col(const ImVec4& c) { return ImGui::GetColorU32(c); }

float Approach(float cur, float target, float dt, float speed) {
    return cur + (target - cur) * (1.f - std::exp(-speed * dt));
}
float EaseOut(float t) {
    t = std::clamp(t, 0.f, 1.f);
    const float u = 1.f - t;
    return 1.f - u * u * u;
}
ImVec4 Lerp4(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}
std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Animated iOS-style switch with hover/on glow. Returns true when clicked (caller applies state).
bool ToggleSwitch(const char* id, bool on) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = 22.f, w = 42.f;
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool clicked = ImGui::IsItemClicked();
    const bool hov = ImGui::IsItemHovered();

    ImGuiStorage* s = ImGui::GetStateStorage();
    const ImGuiID gid = ImGui::GetItemID();
    float t = s->GetFloat(gid, on ? 1.f : 0.f);
    t = Approach(t, on ? 1.f : 0.f, ImGui::GetIO().DeltaTime, 14.f);
    s->SetFloat(gid, t);

    const ImVec4 bg = Lerp4(ImVec4(0.22f, 0.24f, 0.30f, 1.f), Accent(), t);
    const float glow = 0.20f * t + (hov ? 0.10f : 0.f);
    if (glow > 0.01f)
        dl->AddRectFilled(p - ImVec2(3, 3), p + ImVec2(w + 3, h + 3), Col(Accent(glow)), h * 0.5f + 3.f);
    dl->AddRectFilled(p, p + ImVec2(w, h), Col(bg), h * 0.5f);
    dl->AddCircleFilled(ImVec2(p.x + h * 0.5f + t * (w - h), p.y + h * 0.5f), h * 0.5f - 3.f,
                        Col(ImVec4(0.96f, 0.97f, 1.f, 1.f)));
    return clicked;
}

// Slider whose fill/knob glide toward the value. Returns true when the user changed it.
bool SmoothSlider(const char* id, float* v, float mn, float mx, float width, const char* fmt) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = 24.f;
    ImGui::InvisibleButton(id, ImVec2(width, h));
    bool changed = false;
    if (ImGui::IsItemActive()) {
        const float t = std::clamp((ImGui::GetIO().MousePos.x - p.x) / width, 0.f, 1.f);
        const float nv = mn + t * (mx - mn);
        if (nv != *v) { *v = nv; changed = true; }
    }
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const float target = (mx > mn) ? (*v - mn) / (mx - mn) : 0.f;

    ImGuiStorage* s = ImGui::GetStateStorage();
    const ImGuiID gid = ImGui::GetItemID();
    float disp = s->GetFloat(gid, target);
    disp = Approach(disp, target, ImGui::GetIO().DeltaTime, 16.f);
    s->SetFloat(gid, disp);

    const float cy = p.y + h * 0.5f, x = p.x + width * disp;
    dl->AddRectFilled(ImVec2(p.x, cy - 3), ImVec2(p.x + width, cy + 3), Col(ImVec4(1, 1, 1, 0.10f)), 3.f);
    dl->AddRectFilled(ImVec2(p.x, cy - 3), ImVec2(x, cy + 3), Col(Accent(0.9f)), 3.f);
    if (hov || act) dl->AddCircleFilled(ImVec2(x, cy), 14.f, Col(Accent(act ? 0.28f : 0.16f)));
    dl->AddCircleFilled(ImVec2(x, cy), act ? 9.f : 8.f, Col(ImVec4(0.96f, 0.97f, 1.f, 1.f)));

    char buf[32];
    std::snprintf(buf, sizeof buf, fmt, *v);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(buf);
    return changed;
}

void Pill(const char* text, const ImVec4& bg, const ImVec4& fg) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const ImVec2 sz(ts.x + 18.f, ts.y + 6.f);
    dl->AddRectFilled(p, p + sz, Col(bg), sz.y * 0.5f);
    dl->AddText(p + ImVec2(9.f, 3.f), Col(fg), text);
    ImGui::Dummy(sz);
}

// A background process cannot normally steal focus; attaching to the foreground thread's
// input queue is the standard workaround.
void ForceForeground(HWND h) {
    const HWND fg = GetForegroundWindow();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD me = GetCurrentThreadId();
    if (fgThread && fgThread != me) AttachThreadInput(me, fgThread, TRUE);
    SetForegroundWindow(h);
    BringWindowToTop(h);
    if (fgThread && fgThread != me) AttachThreadInput(me, fgThread, FALSE);
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (ImGui_ImplWin32_WndProcHandler(h, msg, w, l)) return TRUE;
    switch (msg) {
        case WM_SYSCOMMAND:
            if ((w & 0xFFF0) == SC_KEYMENU) return 0;   // Alt must not open a system menu
            break;
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
        case WM_SYSCHAR:
            return 0;                                    // no "ding" on Alt+key
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

}  // namespace

// ---------------------------------------------------------------- lifetime ----------------

Overlay::Overlay(Process& proc, CheatEngine& cheats, Esp& esp, Spawner& spawner, const Config& cfg)
    : proc_(proc), cheats_(cheats), esp_(esp), spawner_(spawner), cfg_(cfg) {
    dropDistance_ = spawner.DefaultDistance();
}

Overlay::~Overlay() {
    if (imguiReady_) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
    }
    rtv_.Reset();
    swap_.Reset();
    ctx_.Reset();
    dev_.Reset();
    if (hwnd_) DestroyWindow(hwnd_);
    UnregisterClassW(L"TLOU1TrainerOverlay", GetModuleHandleW(nullptr));
}

bool Overlay::Create() {
    SetProcessDPIAware();   // window rectangles must be in real pixels

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"TLOU1TrainerOverlay";
    if (!RegisterClassExW(&wc)) return false;

    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                            wc.lpszClassName, L"TLOU1 Trainer Overlay", WS_POPUP, 0, 0, winW_, winH_,
                            nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd_) return false;

    // Per-pixel transparency: layered window + DWM glass; we clear the backbuffer to alpha 0.
    SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
    const MARGINS m{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd_, &m);

    if (!CreateDevice()) return false;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;   // click-through until captured

    if (GetFileAttributesA("C:\\Windows\\Fonts\\segoeui.ttf") != INVALID_FILE_ATTRIBUTES)
        io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 17.f);
    ApplyStyle();

    if (!ImGui_ImplWin32_Init(hwnd_)) return false;
    if (!ImGui_ImplDX11_Init(dev_.Get(), ctx_.Get())) return false;
    imguiReady_ = true;
    return true;
}

bool Overlay::CreateDevice() {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = static_cast<UINT>(winW_);
    sd.BufferDesc.Height = static_cast<UINT>(winH_);
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate = {60, 1};
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd_;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got{};
    const HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd,
        swap_.GetAddressOf(), dev_.GetAddressOf(), &got, ctx_.GetAddressOf());
    if (FAILED(hr)) return false;
    return CreateRenderTarget();
}

bool Overlay::CreateRenderTarget() {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> bb;
    if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(bb.GetAddressOf())))) return false;
    return SUCCEEDED(dev_->CreateRenderTargetView(bb.Get(), nullptr, rtv_.GetAddressOf()));
}

void Overlay::ResizeBuffers(int w, int h) {
    if (!swap_ || w < 16 || h < 16) return;
    rtv_.Reset();
    ctx_->OMSetRenderTargets(0, nullptr, nullptr);
    swap_->ResizeBuffers(0, static_cast<UINT>(w), static_cast<UINT>(h), DXGI_FORMAT_UNKNOWN, 0);
    CreateRenderTarget();
}

void Overlay::ApplyStyle() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 14.f; s.ChildRounding = 10.f; s.FrameRounding = 8.f; s.GrabRounding = 8.f;
    s.PopupRounding = 8.f; s.TabRounding = 8.f; s.ScrollbarRounding = 8.f;
    s.WindowBorderSize = 1.f; s.ChildBorderSize = 1.f; s.FrameBorderSize = 0.f;
    s.WindowPadding = ImVec2(16, 14); s.FramePadding = ImVec2(10, 6); s.ItemSpacing = ImVec2(10, 8);
    s.ScrollbarSize = 8.f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]            = ImVec4(0.92f, 0.94f, 0.97f, 1.00f);
    c[ImGuiCol_TextDisabled]    = ImVec4(0.52f, 0.57f, 0.65f, 1.00f);
    c[ImGuiCol_WindowBg]        = ImVec4(0.06f, 0.07f, 0.10f, 0.84f);   // dark glass
    c[ImGuiCol_ChildBg]         = ImVec4(1.00f, 1.00f, 1.00f, 0.00f);
    c[ImGuiCol_PopupBg]         = ImVec4(0.08f, 0.09f, 0.13f, 0.96f);
    c[ImGuiCol_Border]          = ImVec4(1.00f, 1.00f, 1.00f, 0.09f);
    c[ImGuiCol_FrameBg]         = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
    c[ImGuiCol_FrameBgHovered]  = ImVec4(1.00f, 1.00f, 1.00f, 0.10f);
    c[ImGuiCol_FrameBgActive]   = ImVec4(1.00f, 1.00f, 1.00f, 0.14f);
    c[ImGuiCol_Button]          = ImVec4(1.00f, 1.00f, 1.00f, 0.07f);
    c[ImGuiCol_ButtonHovered]   = Accent(0.35f);
    c[ImGuiCol_ButtonActive]    = Accent(0.55f);
    c[ImGuiCol_Header]          = Accent(0.16f);
    c[ImGuiCol_HeaderHovered]   = Accent(0.28f);
    c[ImGuiCol_HeaderActive]    = Accent(0.38f);
    c[ImGuiCol_Tab]             = ImVec4(1.00f, 1.00f, 1.00f, 0.04f);
    c[ImGuiCol_TabHovered]      = Accent(0.40f);
    c[ImGuiCol_TabSelected]     = Accent(0.30f);
    c[ImGuiCol_ScrollbarBg]     = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]   = ImVec4(1, 1, 1, 0.16f);
    c[ImGuiCol_CheckMark]       = Accent();
    c[ImGuiCol_Separator]       = ImVec4(1, 1, 1, 0.08f);
}

// ---------------------------------------------------------------- window / focus ----------

bool Overlay::PumpMessages() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (msg.message == WM_QUIT) return false;
    }
    return true;
}

bool Overlay::InputAllowed() const {
    return proc_.IsGameForeground() || GetForegroundWindow() == hwnd_;
}

bool Overlay::WantsTextInput() const { return imguiReady_ && ImGui::GetIO().WantTextInput; }

void Overlay::SetCapture(bool on) {
    if (on == captured_ || !hwnd_) return;
    captured_ = on;
    LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    const LONG_PTR bits = static_cast<LONG_PTR>(WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    ex = on ? (ex & ~bits) : (ex | bits);          // transparent + no-activate = click-through
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, ex);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    ImGuiIO& io = ImGui::GetIO();
    if (on) {
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        ForceForeground(hwnd_);
    } else {
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        if (HWND g = proc_.MainWindow()) ForceForeground(g);   // hand focus back to the game
    }
}

bool Overlay::TrackGameWindow() {
    if (!proc_.IsAttached()) return false;
    HWND g = proc_.MainWindow();
    if (!g || IsIconic(g) || !IsWindowVisible(g)) return false;
    RECT rc{};
    if (!GetClientRect(g, &rc)) return false;
    POINT tl{0, 0};
    ClientToScreen(g, &tl);
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w < 64 || h < 64) return false;
    if (tl.x != winX_ || tl.y != winY_ || w != winW_ || h != winH_ || !shown_) {
        const bool resized = (w != winW_ || h != winH_);
        winX_ = tl.x; winY_ = tl.y; winW_ = w; winH_ = h;
        SetWindowPos(hwnd_, HWND_TOPMOST, winX_, winY_, winW_, winH_, SWP_NOACTIVATE);
        if (resized) ResizeBuffers(w, h);
    }
    return true;
}

void Overlay::Toast(const std::string& text, bool ok) {
    toasts_.push_back({text, ok, GetTickCount64() / 1000.0});
    if (toasts_.size() > 6) toasts_.erase(toasts_.begin());
}

// ---------------------------------------------------------------- hotkeys -----------------

void Overlay::CaptureRebind() {
    for (int vk = 0x08; vk <= 0xFE; ++vk) {
        if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || (vk >= 0xA0 && vk <= 0xA5)) continue;
        if (!KeyDown(vk)) continue;
        if (vk == VK_ESCAPE) { rebinding_ = false; return; }
        weaponKey_ = Hotkey{vk, KeyDown(VK_CONTROL), KeyDown(VK_SHIFT), KeyDown(VK_MENU)};
        rebinding_ = false;
        poller_.Hold(1002);      // do not fire the new binding immediately
        Toast("Weapon menu key: " + weaponKey_.ToString(), true);
        return;
    }
}

void Overlay::PollHotkeys() {
    const bool allowed = InputAllowed();
    if (rebinding_) { CaptureRebind(); return; }

    if (poller_.Edge(1000, menuKey_, allowed)) menuOpen_ = !menuOpen_;
    if (poller_.Edge(1001, espKey_, allowed)) {
        esp_.settings.enabled = !esp_.settings.enabled;
        Toast(esp_.settings.enabled ? "Highlight ESP: ON" : "Highlight ESP: OFF", true);
        if (esp_.settings.enabled && !esp_.Configured())
            Toast("ESP offsets are not set in config.json", false);
    }
    if (poller_.Edge(1002, weaponKey_, allowed)) weaponOpen_ = !weaponOpen_;
}

// ---------------------------------------------------------------- frame -------------------

void Overlay::Render() {
    const bool want = TrackGameWindow() && InputAllowed();
    if (!want) {
        if (shown_) { ShowWindow(hwnd_, SW_HIDE); shown_ = false; }
        Sleep(20);
        return;
    }
    if (!shown_) { ShowWindow(hwnd_, SW_SHOWNOACTIVATE); shown_ = true; }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    const float dt = ImGui::GetIO().DeltaTime;
    menuAnim_ = Approach(menuAnim_, menuOpen_ ? 1.f : 0.f, dt, 12.f);
    weaponAnim_ = Approach(weaponAnim_, weaponOpen_ ? 1.f : 0.f, dt, 12.f);
    pairAnim_ = Approach(pairAnim_, (menuOpen_ && weaponOpen_) ? 1.f : 0.f, dt, 10.f);
    if (!menuOpen_ && menuAnim_ < 0.003f) menuAnim_ = 0.f;
    if (!weaponOpen_ && weaponAnim_ < 0.003f) weaponAnim_ = 0.f;

    SetCapture(menuOpen_ || weaponOpen_);

    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    esp_.Draw(ImGui::GetBackgroundDrawList(), screen);
    DrawHud();
    DrawMainMenu();
    DrawWeaponMenu();
    DrawToasts();

    ImGui::Render();
    const float clear[4] = {0.f, 0.f, 0.f, 0.f};     // alpha 0 = see-through
    ID3D11RenderTargetView* rtv = rtv_.Get();
    ctx_->OMSetRenderTargets(1, &rtv, nullptr);
    ctx_->ClearRenderTargetView(rtv, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    swap_->Present(1, 0);
}

// Pills listing active cheats (top-left), always visible while the game is focused.
void Overlay::DrawHud() {
    if (!showHud_) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float t = static_cast<float>(ImGui::GetTime());
    float x = 16.f, y = 16.f;

    auto pill = [&](const char* text, const ImVec4& dot) {
        const ImVec2 ts = ImGui::CalcTextSize(text);
        const ImVec2 a(x, y), b(x + ts.x + 36.f, y + ts.y + 10.f);
        dl->AddRectFilled(a, b, IM_COL32(10, 12, 18, 190), 12.f);
        dl->AddRect(a, b, IM_COL32(255, 255, 255, 30), 12.f);
        const float pulse = 0.7f + 0.3f * std::sin(t * 3.f);
        dl->AddCircleFilled(ImVec2(x + 15.f, y + (ts.y + 10.f) * 0.5f), 4.5f,
                            ImGui::ColorConvertFloat4ToU32(ImVec4(dot.x, dot.y, dot.z, pulse)));
        dl->AddText(ImVec2(x + 27.f, y + 5.f), IM_COL32(235, 240, 246, 255), text);
        y += ts.y + 16.f;
    };

    if (esp_.settings.enabled) pill("Highlight ESP", Accent());
    for (const auto& d : cheats_.Defs()) {
        if (d.kind == CheatKind::Adjust) continue;
        const CheatState& st = cheats_.State(d.id);
        if (st.enabled) pill(d.label.c_str(), Green());
    }
}

// ---------------------------------------------------------------- cheat row ---------------

bool Overlay::Matches(const CheatDef& d) const {
    if (!searchBuf_[0]) return true;
    const std::string q = Lower(searchBuf_);
    return Lower(d.label).find(q) != std::string::npos || Lower(d.id).find(q) != std::string::npos;
}

void Overlay::DrawCheatRow(const CheatDef& d, bool quick) {
    CheatState& st = cheats_.State(d.id);
    const bool cfgOk = cheats_.IsConfigured(d.id);

    ImGui::PushID(d.id.c_str());
    ImGui::PushID(quick ? 1 : 0);

    const float x0 = ImGui::GetCursorPosX();
    const float avail = ImGui::GetContentRegionAvail().x;
    const float ctrlW = (d.kind == CheatKind::Adjust) ? (28.f + 6.f + 64.f + 6.f + 28.f) : 42.f;
    const float pinW = 38.f;
    const ImVec2 rowMin = ImGui::GetCursorScreenPos();

    // line 1: label | pin | control
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(d.label.c_str());
    if (!cfgOk) {
        ImGui::SameLine();
        ImGui::TextColored(Amber(), "(needs offset)");
    }

    ImGui::SameLine(x0 + avail - ctrlW - pinW - 8.f);
    ImGui::PushStyleColor(ImGuiCol_Button, st.pinned ? Accent(0.55f) : ImVec4(1, 1, 1, 0.06f));
    ImGui::PushStyleColor(ImGuiCol_Text, st.pinned ? ImVec4(1, 1, 1, 1) : ImVec4(1, 1, 1, 0.50f));
    if (ImGui::Button("PIN", ImVec2(pinW, 24.f))) st.pinned = !st.pinned;
    ImGui::PopStyleColor(2);

    ImGui::SameLine(x0 + avail - ctrlW);
    if (d.kind == CheatKind::Adjust) {
        if (ImGui::Button("-", ImVec2(28.f, 24.f))) cheats_.Adjust(d.id, -1);
        ImGui::SameLine(0.f, 6.f);
        char vb[24];
        if (st.currentValid) std::snprintf(vb, sizeof vb, "%lld", static_cast<long long>(st.current));
        else std::snprintf(vb, sizeof vb, "--");
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0, 0, 0, 0));
        ImGui::Button(vb, ImVec2(64.f, 24.f));     // read-only value display
        ImGui::PopStyleColor(3);
        ImGui::SameLine(0.f, 6.f);
        if (ImGui::Button("+", ImVec2(28.f, 24.f))) cheats_.Adjust(d.id, +1);
    } else {
        if (ToggleSwitch("##t", st.enabled)) cheats_.Toggle(d.id);
    }

    // line 2: hotkeys, status, note
    std::string hint = (d.kind == CheatKind::Toggle)
                           ? d.key.ToString()
                           : ("+ " + d.key.ToString() + "    - " + d.keyDec.ToString());
    ImGui::TextDisabled("%s", hint.c_str());
    if (st.enabled && !st.status.empty()) {
        ImGui::SameLine();
        if (st.status == "Active") ImGui::TextColored(Green(), "ACTIVE");
        else ImGui::TextColored(Amber(), "%s", st.status.c_str());
    }
    if (!d.note.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("- %s", d.note.c_str());
    }

    if (d.kind == CheatKind::SliderToggle) {
        float v = st.slider;
        if (SmoothSlider("##s", &v, d.sMin, d.sMax, avail - 70.f, "%.1fx")) cheats_.SetSlider(d.id, v);
    }

    // subtle hover glow over the whole row
    const ImVec2 rowMax(rowMin.x + avail, ImGui::GetCursorScreenPos().y);
    if (ImGui::IsMouseHoveringRect(rowMin, rowMax))
        ImGui::GetWindowDrawList()->AddRectFilled(rowMin - ImVec2(4, 2), rowMax + ImVec2(4, 0), Col(Accent(0.05f)), 6.f);

    ImGui::Spacing();
    ImGui::PopID();
    ImGui::PopID();
}

// ---------------------------------------------------------------- main menu ---------------

void Overlay::DrawMainMenu() {
    if (menuAnim_ < 0.003f) return;
    ImGuiIO& io = ImGui::GetIO();
    const float e = EaseOut(menuAnim_);
    const float scale = 0.94f + 0.06f * e;
    const ImVec2 base(580.f, std::min(740.f, io.DisplaySize.y - 60.f));
    ImVec2 pos(io.DisplaySize.x * 0.5f - 250.f * pairAnim_, io.DisplaySize.y * 0.5f + (1.f - e) * 18.f);
    pos.x = std::max(pos.x, base.x * 0.5f + 10.f);

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(e, 0.01f));
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(base.x * scale, base.y * scale), ImGuiCond_Always);
    const ImGuiWindowFlags fl = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("##tlou_main", nullptr, fl)) {
        ImGui::PushStyleColor(ImGuiCol_Text, Accent());
        ImGui::TextUnformatted("TLOU1 TRAINER");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextDisabled("Part I  /  single-player");

        const bool att = proc_.IsAttached();
        Pill(att ? "GAME ATTACHED" : "WAITING FOR GAME",
             att ? ImVec4(0.10f, 0.42f, 0.28f, 0.9f) : ImVec4(0.45f, 0.30f, 0.08f, 0.9f), ImVec4(0.92f, 1.f, 0.96f, 1.f));
        char buf[40];
        std::snprintf(buf, sizeof buf, "%d ACTIVE", cheats_.ActiveCount());
        ImGui::SameLine();
        Pill(buf, Accent(0.28f), ImVec4(0.85f, 0.96f, 1.f, 1.f));
        if (esp_.settings.enabled) {
            ImGui::SameLine();
            Pill("ESP ON", ImVec4(0.55f, 0.18f, 0.10f, 0.9f), ImVec4(1.f, 0.9f, 0.85f, 1.f));
        }
        ImGui::Spacing();

        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##search", "Search cheats...", searchBuf_, sizeof searchBuf_);

        // Quick controls: pinned cheats
        ImGui::TextDisabled("QUICK CONTROLS");
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(1, 1, 1, 0.03f));
        ImGui::BeginChild("##quick", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        bool any = false;
        for (const auto& d : cheats_.Defs()) {
            if (!cheats_.State(d.id).pinned) continue;
            DrawCheatRow(d, true);
            any = true;
        }
        if (!any) ImGui::TextDisabled("Pin cheats with the PIN button to keep them here.");
        ImGui::EndChild();
        ImGui::PopStyleColor();

        if (ImGui::BeginTabBar("##tabs")) {
            if (ImGui::BeginTabItem("Cheats")) {
                ImGui::BeginChild("##cheats_scroll", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()));
                if (cheats_.ConfiguredCount() == 0)
                    ImGui::TextColored(Amber(), "No offsets configured yet - fill in config.json (see README).");
                struct Cat { Category c; const char* name; };
                const Cat cats[] = {{Category::Player, "Player"}, {Category::Inventory, "Inventory"}, {Category::Enemies, "Enemies"}};
                const bool searching = searchBuf_[0] != 0;
                for (const Cat& cat : cats) {
                    bool hit = false;
                    for (const auto& d : cheats_.Defs()) if (d.category == cat.c && Matches(d)) { hit = true; break; }
                    if (!hit) continue;
                    ImGui::SetNextItemOpen(true, searching ? ImGuiCond_Always : ImGuiCond_Once);
                    if (ImGui::CollapsingHeader(cat.name)) {
                        for (const auto& d : cheats_.Defs())
                            if (d.category == cat.c && Matches(d)) DrawCheatRow(d, false);
                        ImGui::Spacing();
                    }
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Visuals")) {
                ImGui::BeginChild("##vis", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()));
                EspSettings& s = esp_.settings;
                const float x0 = ImGui::GetCursorPosX(), avail = ImGui::GetContentRegionAvail().x;

                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted("Infected / Human Highlight");
                ImGui::SameLine(x0 + avail - 42.f);
                if (ToggleSwitch("##esp", s.enabled)) s.enabled = !s.enabled;
                ImGui::TextDisabled("%s", espKey_.ToString().c_str());
                if (!esp_.Configured())
                    ImGui::TextColored(Amber(), "ESP offsets are not set in config.json (\"esp\" section).");
                else
                    ImGui::TextDisabled("Tracking %zu entities", esp_.Count());
                ImGui::Spacing();

                ImGui::TextUnformatted("Max distance (0 = unlimited)");
                SmoothSlider("##dist", &s.maxDistance, 0.f, 300.f, avail - 80.f, "%.0f m");
                ImGui::TextUnformatted("Glow intensity");
                SmoothSlider("##glow", &s.glow, 0.f, 1.f, avail - 80.f, "%.2f");
                ImGui::Spacing();
                ImGui::Checkbox("Box", &s.showBox);
                ImGui::SameLine();
                ImGui::Checkbox("Type label", &s.showLabel);
                ImGui::SameLine();
                ImGui::Checkbox("Distance", &s.showDistance);
                ImGui::Spacing();
                ImGui::ColorEdit3("Infected", &s.infectedColor.x, ImGuiColorEditFlags_NoInputs);
                ImGui::ColorEdit3("Humans", &s.humanColor.x, ImGuiColorEditFlags_NoInputs);
                ImGui::EndChild();
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Settings")) {
                ImGui::BeginChild("##set", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()));
                ImGui::TextDisabled("Weapon menu key");
                ImGui::TextUnformatted(weaponKey_.ToString().c_str());
                ImGui::SameLine();
                if (ImGui::Button(rebinding_ ? "Press a key... (Esc cancels)" : "Rebind")) rebinding_ = !rebinding_;
                ImGui::Spacing();
                ImGui::Checkbox("Show active-cheat pills on screen", &showHud_);
                ImGui::Spacing();
                if (ImGui::Button("Disable all cheats")) cheats_.DisableAll();
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::TextDisabled("Process: %s", cfg_.processName.c_str());
                if (proc_.IsAttached())
                    ImGui::TextDisabled("PID %lu   base 0x%llX", static_cast<unsigned long>(proc_.Pid()),
                                        static_cast<unsigned long long>(proc_.Base()));
                ImGui::TextDisabled("%d / %zu cheats have offsets", cheats_.ConfiguredCount(), cheats_.Defs().size());
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::TextDisabled("%s Menu   %s ESP   %s Weapons", menuKey_.ToString().c_str(),
                            espKey_.ToString().c_str(), weaponKey_.ToString().c_str());
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

// ---------------------------------------------------------------- weapon menu -------------

void Overlay::DrawWeaponMenu() {
    if (weaponAnim_ < 0.003f) return;
    ImGuiIO& io = ImGui::GetIO();
    const float e = EaseOut(weaponAnim_);
    const float scale = 0.94f + 0.06f * e;
    const ImVec2 base(470.f, std::min(620.f, io.DisplaySize.y - 60.f));
    float cx = io.DisplaySize.x * 0.5f + 330.f * pairAnim_;
    cx = std::min(cx, io.DisplaySize.x - base.x * 0.5f - 10.f);
    const ImVec2 pos(cx, io.DisplaySize.y * 0.5f + (1.f - e) * 18.f);

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(e, 0.01f));
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(base.x * scale, base.y * scale), ImGuiCond_Always);
    const ImGuiWindowFlags fl = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("##tlou_weapons", nullptr, fl)) {
        const auto& weapons = spawner_.Weapons();

        ImGui::PushStyleColor(ImGuiCol_Text, Accent());
        ImGui::TextUnformatted("WEAPON MENU");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextDisabled("%s", weaponKey_.ToString().c_str());

        Pill(spawner_.CanGive() ? "GIVE READY" : "GIVE: NO SLOT CONFIGURED",
             spawner_.CanGive() ? ImVec4(0.10f, 0.42f, 0.28f, 0.9f) : ImVec4(0.45f, 0.30f, 0.08f, 0.9f),
             ImVec4(0.95f, 1.f, 0.97f, 1.f));
        ImGui::SameLine();
        Pill(spawner_.CanSpawn() ? "DROP READY" : "DROP: NOT CONFIGURED",
             spawner_.CanSpawn() ? ImVec4(0.10f, 0.42f, 0.28f, 0.9f) : ImVec4(0.45f, 0.30f, 0.08f, 0.9f),
             ImVec4(0.95f, 1.f, 0.97f, 1.f));
        ImGui::Spacing();

        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##wsearch", "Search weapons...", weaponSearch_, sizeof weaponSearch_);

        // category pills (built from config order of first appearance)
        std::vector<std::string> cats;
        for (const auto& w : weapons)
            if (std::find(cats.begin(), cats.end(), w.category) == cats.end()) cats.push_back(w.category);
        const float rightEdge = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
        auto catButton = [&](const std::string& label, const std::string& value) {
            const bool sel = (weaponCategory_ == value);
            ImGui::PushStyleColor(ImGuiCol_Button, sel ? Accent(0.5f) : ImVec4(1, 1, 1, 0.06f));
            if (ImGui::SmallButton(label.c_str())) weaponCategory_ = value;
            ImGui::PopStyleColor();
            const float nextW = ImGui::CalcTextSize("MMMMMMMMMM").x;   // rough width of the next pill
            if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + nextW < rightEdge) ImGui::SameLine();
        };
        catButton("All", "");
        for (const auto& c : cats) catButton(c, c);
        ImGui::NewLine();

        // list
        ImGui::BeginChild("##wlist", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 3.6f), ImGuiChildFlags_Borders);
        const std::string q = Lower(weaponSearch_);
        const float lx0 = ImGui::GetCursorPosX(), lav = ImGui::GetContentRegionAvail().x;
        for (int i = 0; i < static_cast<int>(weapons.size()); ++i) {
            const WeaponEntry& w = weapons[i];
            if (!weaponCategory_.empty() && w.category != weaponCategory_) continue;
            if (!q.empty() && Lower(w.name).find(q) == std::string::npos) continue;
            ImGui::PushID(i);
            if (ImGui::Selectable(w.name.c_str(), selectedWeapon_ == i, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, 26.f))) {
                selectedWeapon_ = i;
                if (ImGui::IsMouseDoubleClicked(0)) spawner_.Give(w);   // double-click = give
            }
            ImGui::SameLine(lx0 + lav - 150.f);
            if (w.id == 0) ImGui::TextColored(Amber(), "%s - no id", w.category.c_str());
            else ImGui::TextDisabled("%s", w.category.c_str());
            ImGui::PopID();
        }
        ImGui::EndChild();

        // actions
        const float avail = ImGui::GetContentRegionAvail().x;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Drop distance");
        ImGui::SameLine();
        SmoothSlider("##dd", &dropDistance_, 0.5f, 6.f, avail - 190.f, "%.1f m");

        const bool has = selectedWeapon_ >= 0 && selectedWeapon_ < static_cast<int>(weapons.size());
        ImGui::BeginDisabled(!has);
        const float bw = (avail - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (ImGui::Button("Give / Equip", ImVec2(bw, 34.f))) spawner_.Give(weapons[selectedWeapon_]);
        ImGui::SameLine();
        if (ImGui::Button("Drop in Front", ImVec2(bw, 34.f))) spawner_.SpawnInFront(weapons[selectedWeapon_], dropDistance_);
        ImGui::EndDisabled();

        ImGui::TextDisabled("Double-click a weapon to give it. Rebind the key in Settings.");
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

// ---------------------------------------------------------------- toasts ------------------

void Overlay::DrawToasts() {
    const double now = GetTickCount64() / 1000.0;
    constexpr float kLife = 3.2f;
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(),
                                 [&](const ToastItem& t) { return now - t.born > kLife; }),
                  toasts_.end());

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    float y = screen.y - 90.f;
    for (int i = static_cast<int>(toasts_.size()) - 1; i >= 0; --i) {
        const ToastItem& t = toasts_[i];
        const float age = static_cast<float>(now - t.born);
        const float a = std::min(1.f, age / 0.18f) * std::min(1.f, (kLife - age) / 0.45f);
        const float slide = (1.f - std::min(1.f, age / 0.18f)) * 12.f;

        const ImVec2 ts = ImGui::CalcTextSize(t.text.c_str());
        const float w = ts.x + 46.f, h = ts.y + 20.f;
        const float x = screen.x * 0.5f - w * 0.5f;
        const ImVec2 mn(x, y - h + slide), mx(x + w, y + slide);
        const ImVec4 tone = t.ok ? Green() : Amber();
        dl->AddRectFilled(mn, mx, IM_COL32(10, 12, 18, static_cast<int>(a * 225)), 12.f);
        dl->AddRect(mn, mx, ImGui::ColorConvertFloat4ToU32(ImVec4(tone.x, tone.y, tone.z, a * 0.55f)), 12.f);
        dl->AddCircleFilled(ImVec2(mn.x + 18.f, (mn.y + mx.y) * 0.5f), 4.f,
                            ImGui::ColorConvertFloat4ToU32(ImVec4(tone.x, tone.y, tone.z, a)));
        dl->AddText(ImVec2(mn.x + 32.f, mn.y + 10.f), IM_COL32(236, 241, 247, static_cast<int>(a * 255)), t.text.c_str());
        y -= h + 8.f;
    }
}

}  // namespace tlou
