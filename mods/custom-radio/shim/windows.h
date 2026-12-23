// Minimal stand-ins for the few Windows calls the ported files use (Linux x86-64).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <sys/mman.h>
#include <sys/uio.h>
#include <unistd.h>

using HRESULT = int32_t;
using DWORD = uint32_t;
using ULONGLONG = unsigned long long;
constexpr HRESULT S_OK = 0;
inline bool FAILED(HRESULT hr) { return hr < 0; }

// The game is Windows x64 code: everything it calls, and everything called in it, uses that convention.
#define GAME_ABI __attribute__((ms_abi))

inline unsigned long long GetTickCount64()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull;
}
inline void Sleep(unsigned ms) { usleep(ms * 1000u); }

// Memory copies that answer false instead of faulting (the kernel does the copy and reports a bad address).
inline bool safe_read(const void* src, void* dst, size_t n)
{
    if (!n) return true;
    iovec l{dst, n}, r{const_cast<void*>(src), n};
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (ssize_t)n;
}
inline bool safe_write(void* dst, const void* src, size_t n)
{
    if (!n) return true;
    iovec l{const_cast<void*>(src), n}, r{dst, n};
    return process_vm_writev(getpid(), &l, 1, &r, 1, 0) == (ssize_t)n;
}

inline std::string narrow_path(const std::wstring& w)
{
    std::string s;
    for (wchar_t wc : w) {
        uint32_t c = (uint32_t)wc;
        if (c < 0x80) s += (char)c;
        else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | ((c >> 6) & 0x3F)); s += (char)(0x80 | (c & 0x3F)); }
        else { s += (char)(0xF0 | c >> 18); s += (char)(0x80 | ((c >> 12) & 0x3F)); s += (char)(0x80 | ((c >> 6) & 0x3F)); s += (char)(0x80 | (c & 0x3F)); }
    }
    return s;
}
inline FILE* _wfopen(const wchar_t* path, const wchar_t* mode)
{
    return fopen(narrow_path(path).c_str(), narrow_path(mode).c_str());
}

constexpr int MEM_COMMIT = 1, MEM_RESERVE = 2, PAGE_READWRITE = 4;
inline void* VirtualAlloc(void*, size_t n, int, int)
{
    void* p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? nullptr : p;
}
