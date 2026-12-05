// Exercises RemoteProcess against this process itself, so it needs no root and runs in CI.
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "MemoryFunctions.hpp"

namespace {
int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

auto addr(const void* p) { return reinterpret_cast<uintptr_t>(p); }
}  // namespace

int main() {
    auto proc = RemoteProcess::self();
    check(proc.ok(), "self() is ok");

    volatile int32_t number = 123456;
    int32_t read_back = 0;
    check(proc.read(addr(const_cast<int32_t*>(&number)), read_back) == KERN_SUCCESS && read_back == 123456,
          "read int");
    check(proc.write(addr(const_cast<int32_t*>(&number)), int32_t{-42}) == KERN_SUCCESS && number == -42,
          "write int");

    char text[32] = "Long char array";
    std::string s;
    check(proc.read_cstring(addr(text), s) == KERN_SUCCESS && s == "Long char array", "read_cstring");
    check(proc.read_cstring(addr(text), s, 4) == KERN_SUCCESS && s == "Long", "read_cstring max_len");
    const char replacement[] = "Hi";
    check(proc.write_bytes(addr(text), std::as_bytes(std::span(replacement))) == KERN_SUCCESS &&
              std::strcmp(text, "Hi") == 0,
          "write string bytes");

    int32_t bad = 0;
    check(proc.read(0, bad) != KERN_SUCCESS, "read of unmapped address fails");

    // A value unlikely to be anywhere else; the search must find our copy of it.
    volatile int32_t needle = 0x5EA2C4ED;
    auto hits = proc.find(int32_t{0x5EA2C4ED});
    bool found = false;
    for (auto h : hits) found |= h == addr(const_cast<int32_t*>(&needle));
    check(found, "find locates the variable");

    // Read-only page: plain write must fail, forced write must succeed and keep it read-only.
    void* page = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    check(page != MAP_FAILED, "mmap");
    mprotect(page, 4096, PROT_READ);
    auto* ro = static_cast<int32_t*>(page);
    check(proc.write(addr(ro), int32_t{7}) == KERN_PROTECTION_FAILURE, "write to read-only page is refused");
    check(proc.write(addr(ro), int32_t{7}, true) == KERN_SUCCESS && *ro == 7, "forced write to read-only page");
    check(proc.write(addr(ro), int32_t{8}) == KERN_PROTECTION_FAILURE, "page is read-only again afterwards");
    munmap(page, 4096);

    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
