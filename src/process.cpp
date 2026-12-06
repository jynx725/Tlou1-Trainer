#include "process.hpp"

#include <tlhelp32.h>

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace tlou {
namespace {

struct EnumCtx {
    DWORD     pid;
    HWND      best;
    long long area;
};

BOOL CALLBACK EnumProc(HWND h, LPARAM lp) {
    auto* c = reinterpret_cast<EnumCtx*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != c->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    RECT r{};
    if (!GetClientRect(h, &r)) return TRUE;
    const long long a = static_cast<long long>(r.right) * r.bottom;
    if (a > c->area) { c->area = a; c->best = h; }
    return TRUE;
}

}  // namespace

bool Process::Attach(const std::wstring& exeName) {
    Detach();

    DWORD pid = 0;
    {
        UniqueHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
        if (!snap) return false;
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap.get(), &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, exeName.c_str()) == 0) { pid = pe.th32ProcessID; break; }
            } while (Process32NextW(snap.get(), &pe));
        }
    }
    if (!pid) return false;

    UniqueHandle h(OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                                   PROCESS_QUERY_INFORMATION | PROCESS_CREATE_THREAD | SYNCHRONIZE,
                               FALSE, pid));
    if (!h) return false;

    // The module list can be incomplete while the game is still starting: retry briefly.
    uintptr_t base = 0;
    size_t size = 0;
    for (int attempt = 0; attempt < 10 && !base; ++attempt) {
        UniqueHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid));
        if (!snap) {
            if (GetLastError() == ERROR_BAD_LENGTH) { Sleep(50); continue; }
            break;
        }
        MODULEENTRY32W me{};
        me.dwSize = sizeof(me);
        if (Module32FirstW(snap.get(), &me)) {
            do {
                if (_wcsicmp(me.szModule, exeName.c_str()) == 0) {
                    base = reinterpret_cast<uintptr_t>(me.modBaseAddr);
                    size = me.modBaseSize;
                    break;
                }
            } while (Module32NextW(snap.get(), &me));
        }
        if (!base) Sleep(50);
    }
    if (!base || !size) return false;

    handle_ = std::move(h);
    pid_ = pid;
    base_ = base;
    imageSize_ = size;
    hwnd_ = nullptr;
    lastWindowScan_ = 0;
    return true;
}

void Process::Detach() {
    handle_.reset();
    pid_ = 0;
    base_ = 0;
    imageSize_ = 0;
    hwnd_ = nullptr;
}

bool Process::IsAlive() const {
    return handle_ && WaitForSingleObject(handle_.get(), 0) == WAIT_TIMEOUT;
}

HWND Process::MainWindow() {
    const ULONGLONG now = GetTickCount64();
    if (hwnd_ && IsWindow(hwnd_) && now - lastWindowScan_ < 1000) return hwnd_;
    lastWindowScan_ = now;
    if (!IsAttached()) { hwnd_ = nullptr; return nullptr; }
    EnumCtx c{pid_, nullptr, 0};
    EnumWindows(EnumProc, reinterpret_cast<LPARAM>(&c));
    hwnd_ = c.best;
    return hwnd_;
}

bool Process::IsGameForeground() const {
    if (!IsAttached()) return false;
    const HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == pid_;
}

bool Process::ReadRaw(uintptr_t addr, void* out, size_t size) const {
    if (!handle_ || !out || size == 0 || size > (256u << 20)) return false;
    if (!IsPlausible(addr) || !IsPlausible(addr + size - 1)) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(handle_.get(), reinterpret_cast<LPCVOID>(addr), out, size, &got) &&
           got == size;
}

bool Process::WriteRaw(uintptr_t addr, const void* data, size_t size) const {
    if (!handle_ || !data || size == 0 || size > (16u << 20)) return false;
    if (!IsPlausible(addr) || !IsPlausible(addr + size - 1)) return false;
    SIZE_T put = 0;
    return WriteProcessMemory(handle_.get(), reinterpret_cast<LPVOID>(addr), data, size, &put) &&
           put == size;
}

bool Process::WriteCode(uintptr_t addr, const void* data, size_t size) const {
    if (!handle_ || !IsPlausible(addr) || !IsPlausible(addr + size - 1)) return false;
    DWORD old = 0;
    if (!VirtualProtectEx(handle_.get(), reinterpret_cast<LPVOID>(addr), size,
                          PAGE_EXECUTE_READWRITE, &old))
        return false;
    const bool ok = WriteRaw(addr, data, size);
    DWORD tmp = 0;
    VirtualProtectEx(handle_.get(), reinterpret_cast<LPVOID>(addr), size, old, &tmp);
    FlushInstructionCache(handle_.get(), reinterpret_cast<LPCVOID>(addr), size);
    return ok;
}

bool Process::ResolveChain(const PointerChain& chain, uintptr_t& out) const {
    if (!IsAttached() || !chain.IsSet()) return false;
    uintptr_t cur = base_ + static_cast<uintptr_t>(chain.base);
    for (uint64_t off : chain.offsets) {
        uint64_t ptr = 0;
        if (!Read(cur, ptr) || !IsPlausible(ptr)) return false;
        cur = static_cast<uintptr_t>(ptr + off);
    }
    if (!IsPlausible(cur)) return false;
    out = cur;
    return true;
}

bool Process::ScanPattern(const std::string& pattern, uintptr_t& out) const {
    if (!handle_) return false;
    std::vector<uint8_t> bytes, mask;  // mask: 1 = must match, 0 = wildcard
    std::istringstream ss(pattern);
    std::string tok;
    while (ss >> tok) {
        if (tok == "?" || tok == "??") {
            bytes.push_back(0);
            mask.push_back(0);
        } else {
            if (tok.size() != 2) return false;
            char* end = nullptr;
            const unsigned long v = std::strtoul(tok.c_str(), &end, 16);
            if (*end != '\0') return false;
            bytes.push_back(static_cast<uint8_t>(v));
            mask.push_back(1);
        }
    }
    if (bytes.empty() || mask.front() == 0) return false;

    const size_t n = bytes.size();
    constexpr size_t kChunk = 4u << 20;
    std::vector<uint8_t> buf;
    uintptr_t addr = base_;
    const uintptr_t end = base_ + imageSize_;

    while (addr < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQueryEx(handle_.get(), reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi))) break;
        const uintptr_t rs = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const uintptr_t re = std::min<uintptr_t>(rs + mbi.RegionSize, end);
        if (re <= addr) break;

        const bool readable = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
        if (readable) {
            uintptr_t p = std::max<uintptr_t>(addr, rs);
            while (p < re) {
                const size_t len = static_cast<size_t>(std::min<uintptr_t>(kChunk, re - p));
                buf.resize(len);
                if (!ReadRaw(p, buf.data(), len)) break;
                if (len >= n) {
                    for (size_t i = 0; i + n <= len; ++i) {
                        if (buf[i] != bytes[0]) continue;
                        bool ok = true;
                        for (size_t j = 1; j < n; ++j) {
                            if (mask[j] && buf[i + j] != bytes[j]) { ok = false; break; }
                        }
                        if (ok) { out = p + i; return true; }
                    }
                }
                if (p + len >= re) break;
                p += len - (n - 1);  // overlap so matches spanning chunk borders are found
            }
        }
        addr = re;
    }
    return false;
}

bool Process::CallRemote(uintptr_t fn, uint64_t arg0, const void* blob, size_t blobSize,
                         DWORD timeoutMs) const {
    if (!handle_ || !IsPlausible(fn) || !blob || blobSize == 0 || blobSize > 4096) return false;

    const size_t blobPad = (blobSize + 63) & ~static_cast<size_t>(63);
    constexpr size_t kCodeMax = 64;
    const size_t total = blobPad + kCodeMax;

    void* remote = VirtualAllocEx(handle_.get(), nullptr, total, MEM_COMMIT | MEM_RESERVE,
                                  PAGE_EXECUTE_READWRITE);
    if (!remote) return false;
    const uintptr_t rb = reinterpret_cast<uintptr_t>(remote);

    // Stub (x64 Windows ABI, stack aligned for the call):
    //   sub rsp,28h ; mov rcx,arg0 ; mov rdx,blob ; mov rax,fn ; call rax ; add rsp,28h ; xor eax,eax ; ret
    std::vector<uint8_t> code;
    auto emit = [&](std::initializer_list<uint8_t> b) { code.insert(code.end(), b); };
    auto imm64 = [&](uint64_t v) {
        for (int i = 0; i < 8; ++i) code.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    emit({0x48, 0x83, 0xEC, 0x28});
    emit({0x48, 0xB9}); imm64(arg0);
    emit({0x48, 0xBA}); imm64(static_cast<uint64_t>(rb));
    emit({0x48, 0xB8}); imm64(static_cast<uint64_t>(fn));
    emit({0xFF, 0xD0});
    emit({0x48, 0x83, 0xC4, 0x28});
    emit({0x31, 0xC0, 0xC3});

    auto fail = [&]() {
        VirtualFreeEx(handle_.get(), remote, 0, MEM_RELEASE);
        return false;
    };
    if (code.size() > kCodeMax) return fail();
    if (!WriteRaw(rb, blob, blobSize)) return fail();
    if (!WriteRaw(rb + blobPad, code.data(), code.size())) return fail();
    FlushInstructionCache(handle_.get(), remote, total);

    UniqueHandle th(CreateRemoteThread(handle_.get(), nullptr, 0,
                                       reinterpret_cast<LPTHREAD_START_ROUTINE>(rb + blobPad),
                                       nullptr, 0, nullptr));
    if (!th) return fail();

    const DWORD w = WaitForSingleObject(th.get(), timeoutMs);
    if (w == WAIT_OBJECT_0) {
        VirtualFreeEx(handle_.get(), remote, 0, MEM_RELEASE);
        return true;
    }
    return false;  // timed out: leak remote memory on purpose (see header)
}

}  // namespace tlou
