// Reads through bad pointers must fail, not end the process (needs /EHa with clang-cl).
#include "../src/skeleton.hpp"

#include <Windows.h>

#include <cstdio>

static int fails;
#define CK(x) do { const bool ok_ = (x); std::printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); fails += !ok_; } while (0)

int main() {
    char b[64];
    int x = 7, y = 0;
    auto read = [&](const void* at, size_t n) { return skel::read_bytes(reinterpret_cast<uintptr_t>(at), b, n); };
    CK(skel::read_bytes(reinterpret_cast<uintptr_t>(&x), &y, 4) && y == 7);
    CK(!read(nullptr, 4) && !read(reinterpret_cast<void*>(0x20), 4) && !read(reinterpret_cast<void*>(~uintptr_t(1)), 4));
    char* p = static_cast<char*>(VirtualAlloc(nullptr, 8192, MEM_RESERVE, PAGE_READWRITE));
    CK(!read(p, 4));
    VirtualAlloc(p, 4096, MEM_COMMIT, PAGE_READWRITE);
    CK(read(p, 4) && !read(p + 4090, 16));
    DWORD old;
    VirtualProtect(p, 4096, PAGE_NOACCESS, &old);
    CK(!read(p, 4));
    std::printf("%d failed\n", fails);
    return fails != 0;
}
