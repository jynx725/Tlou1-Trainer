// main.cpp - wires the modules together and runs the loop.
//   attach to game -> poll hotkeys -> write cheats -> read ESP data -> render overlay
#include <atomic>
#include <cstdio>
#include <string>

#include "cheats.hpp"
#include "esp.hpp"
#include "offsets.hpp"
#include "overlay.hpp"
#include "process.hpp"
#include "spawner.hpp"

using namespace tlou;

namespace {

std::atomic<bool> g_quit{false};

BOOL WINAPI ConsoleHandler(DWORD type) {
    g_quit = true;
    if (type == CTRL_CLOSE_EVENT) Sleep(3000);   // give the main loop time to restore patched code
    return TRUE;
}

std::string ExeDir() {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    std::string s(path);
    const size_t slash = s.find_last_of("\\/");
    return slash == std::string::npos ? std::string(".") : s.substr(0, slash);
}

}  // namespace

int main(int argc, char** argv) {
    SetConsoleTitleA("TLOU1 Trainer");
    SetConsoleCtrlHandler(ConsoleHandler, TRUE);

    const std::string cfgPath = (argc > 1) ? argv[1] : ExeDir() + "\\config.json";
    Config cfg;
    std::string err;
    if (!LoadConfig(cfgPath, cfg, err)) {
        std::printf("[!] %s\n", err.c_str());
        std::printf("Press Enter to exit.\n");
        std::getchar();
        return 1;
    }
    std::printf("[+] Loaded %s (process: %s)\n", cfgPath.c_str(), cfg.processName.c_str());

    Process proc;
    CheatEngine cheats(proc, cfg);
    Esp esp(proc, cfg);
    Spawner spawner(proc, cfg);
    Overlay overlay(proc, cheats, esp, spawner, cfg);

    if (!overlay.Create()) {
        std::printf("[!] Failed to create the overlay (DirectX 11 required).\n");
        std::getchar();
        return 1;
    }

    NotifyFn toast = [&](const std::string& msg, bool ok) { overlay.Toast(msg, ok); };
    cheats.SetNotify(toast);
    spawner.SetNotify(toast);

    const std::wstring exeName(cfg.processName.begin(), cfg.processName.end());
    ULONGLONG lastAttempt = 0;
    std::printf("[*] Waiting for %s ... (run the game in BORDERLESS WINDOWED mode)\n", cfg.processName.c_str());

    while (!g_quit && overlay.PumpMessages()) {
        const ULONGLONG now = GetTickCount64();

        // --- attach / detach management (survives game restarts) ---------------------------
        if (!proc.IsAttached()) {
            if (now - lastAttempt >= 1000) {
                lastAttempt = now;
                if (proc.Attach(exeName)) {
                    std::printf("[+] Attached: PID %lu, base 0x%llX\n", static_cast<unsigned long>(proc.Pid()),
                                static_cast<unsigned long long>(proc.Base()));
                    overlay.Toast("Attached to game", true);
                }
            }
        } else if (!proc.IsAlive()) {
            std::printf("[-] Game closed.\n");
            proc.Detach();
            cheats.OnDetach();
            esp.Clear();
        }

        // --- input -----------------------------------------------------------------------------
        overlay.PollHotkeys();
        cheats.PollHotkeys(overlay.InputAllowed() && !overlay.WantsTextInput());

        // --- work ------------------------------------------------------------------------------
        cheats.Tick();
        esp.Update();

        // --- draw (vsync-limited; sleeps while the game is not focused) ---------------------
        overlay.Render();
    }

    // Leave the game exactly as we found it.
    cheats.RestoreAll();
    std::printf("[*] Bye.\n");
    return 0;
}
