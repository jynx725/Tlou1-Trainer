// process.hpp - RAII process attach + validated memory access.
// Every read/write goes through ReadRaw/WriteRaw, which reject null / out-of-range
// addresses and short transfers, so loading screens or level transitions (where pointers
// briefly point at nothing) simply return false instead of crashing anything.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

#include "offsets.hpp"

namespace tlou {

// Owns a Win32 HANDLE; closes it on destruction.
class UniqueHandle {
public:
    UniqueHandle() = default;
    explicit UniqueHandle(HANDLE h) : h_(h) {}
    ~UniqueHandle() { reset(); }
    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;
    UniqueHandle(UniqueHandle&& o) noexcept : h_(o.h_) { o.h_ = nullptr; }
    UniqueHandle& operator=(UniqueHandle&& o) noexcept {
        if (this != &o) { reset(); h_ = o.h_; o.h_ = nullptr; }
        return *this;
    }
    void reset(HANDLE h = nullptr) {
        if (h_ && h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
        h_ = h;
    }
    HANDLE get() const { return h_; }
    explicit operator bool() const { return h_ && h_ != INVALID_HANDLE_VALUE; }

private:
    HANDLE h_ = nullptr;
};

class Process {
public:
    bool Attach(const std::wstring& exeName);
    void Detach();
    bool IsAttached() const { return static_cast<bool>(handle_); }
    bool IsAlive() const;

    DWORD     Pid() const { return pid_; }
    uintptr_t Base() const { return base_; }          // ASLR-aware image base
    size_t    ImageSize() const { return imageSize_; }

    HWND MainWindow();                 // largest visible top-level window of the process (cached)
    bool IsGameForeground() const;

    static bool IsPlausible(uint64_t p) { return p >= 0x10000ull && p < 0x00007FFFFFFE0000ull; }

    bool ReadRaw(uintptr_t addr, void* out, size_t size) const;
    bool WriteRaw(uintptr_t addr, const void* data, size_t size) const;
    bool WriteCode(uintptr_t addr, const void* data, size_t size) const;  // adjusts page protection

    template <class T> bool Read(uintptr_t addr, T& out) const {
        static_assert(std::is_trivially_copyable_v<T>);
        return ReadRaw(addr, &out, sizeof(T));
    }
    template <class T> bool Write(uintptr_t addr, const T& v) const {
        static_assert(std::is_trivially_copyable_v<T>);
        return WriteRaw(addr, &v, sizeof(T));
    }

    // Walk a PointerChain (see offsets.hpp). false if any link is null/implausible/unreadable.
    bool ResolveChain(const PointerChain& chain, uintptr_t& out) const;

    // Scan the main module for an AOB pattern ("48 8B ?? 05"). First byte must be concrete.
    bool ScanPattern(const std::string& pattern, uintptr_t& out) const;

    // Run `fn(arg0, &blob)` once inside the game via a short-lived remote thread.
    // The blob is copied into temporary remote memory; rcx = arg0, rdx = remote blob address.
    // If the thread does not finish before the timeout, remote memory is intentionally leaked
    // (freeing it under a running thread would crash the game).
    bool CallRemote(uintptr_t fn, uint64_t arg0, const void* blob, size_t blobSize,
                    DWORD timeoutMs) const;

private:
    UniqueHandle handle_;
    DWORD        pid_ = 0;
    uintptr_t    base_ = 0;
    size_t       imageSize_ = 0;
    HWND         hwnd_ = nullptr;
    ULONGLONG    lastWindowScan_ = 0;
};

}  // namespace tlou
