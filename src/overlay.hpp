// overlay.hpp - transparent DirectX 11 + ImGui overlay window that tracks the game window.
// Click-through while hidden; takes focus while a menu is open.
// The game must run in BORDERLESS WINDOWED mode (exclusive fullscreen cannot be overlaid).
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <string>
#include <vector>

#include "cheats.hpp"
#include "esp.hpp"
#include "offsets.hpp"
#include "process.hpp"
#include "spawner.hpp"

namespace tlou {

class Overlay {
public:
    Overlay(Process& proc, CheatEngine& cheats, Esp& esp, Spawner& spawner, const Config& cfg);
    ~Overlay();
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;

    bool Create();
    bool PumpMessages();              // false once WM_QUIT was received
    void PollHotkeys();               // Alt+W / Alt+E / Alt+G (debounced)
    void Render();                    // one frame
    void Toast(const std::string& text, bool ok = true);

    HWND Hwnd() const { return hwnd_; }
    bool InputAllowed() const;        // game or overlay is the foreground window
    bool WantsTextInput() const;      // typing into a search box

private:
    struct ToastItem { std::string text; bool ok; double born; };

    bool CreateDevice();
    bool CreateRenderTarget();
    void ResizeBuffers(int w, int h);
    void ApplyStyle();
    void SetCapture(bool on);
    bool TrackGameWindow();           // positions the overlay on the game; false = hide
    void CaptureRebind();

    void DrawHud();
    void DrawMainMenu();
    void DrawWeaponMenu();
    void DrawToasts();
    void DrawCheatRow(const CheatDef& d, bool quick);
    bool Matches(const CheatDef& d) const;

    Process&      proc_;
    CheatEngine&  cheats_;
    Esp&          esp_;
    Spawner&      spawner_;
    const Config& cfg_;

    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Device>           dev_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext>    ctx_;
    Microsoft::WRL::ComPtr<IDXGISwapChain>         swap_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv_;
    bool imguiReady_ = false;

    int  winX_ = 0, winY_ = 0, winW_ = 1280, winH_ = 720;
    bool shown_ = false;

    bool  menuOpen_ = false, weaponOpen_ = false, captured_ = false;
    float menuAnim_ = 0.f, weaponAnim_ = 0.f, pairAnim_ = 0.f;
    bool  showHud_ = true;

    Hotkey menuKey_{'W', false, false, true};
    Hotkey espKey_{'E', false, false, true};
    Hotkey weaponKey_{'G', false, false, true};
    bool   rebinding_ = false;
    HotkeyPoller poller_;

    char searchBuf_[64] = {};
    char weaponSearch_[64] = {};
    std::string weaponCategory_;          // empty = all
    int   selectedWeapon_ = -1;
    float dropDistance_ = 2.0f;

    std::vector<ToastItem> toasts_;
};

}  // namespace tlou
