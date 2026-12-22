// Can a program signed as the Mac app is (the hardened runtime, assets/macos/entitlements.plist) run code it wrote
// itself? As LLVM's JITLink does for the translated game (src/jit): memory mapped to write, then made executable, no
// MAP_JIT. The release workflow signs and runs this before it notarizes the app: CI has no ROM set to translate.
//   exit 0: the code ran; 1: the system refused
#include <libkern/OSCacheControl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

int main(void) {
#if defined(__aarch64__)
    static const uint32_t code[] = {0x52800540, 0xD65F03C0}; // mov w0, #42; ret
    const char* arch = "Apple silicon";
#else
    static const uint8_t code[] = {0xB8, 42, 0, 0, 0, 0xC3}; // mov eax, 42; ret
    const char* arch = "Intel";
#endif
    const size_t size = 1 << 16;
    void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) return perror("mmap"), 1;
    memcpy(p, code, sizeof code);
    if (mprotect(p, size, PROT_READ | PROT_EXEC) != 0) return perror("mprotect"), 1;
    sys_icache_invalidate(p, sizeof code);
    int (*fn)(void);
    memcpy(&fn, &p, sizeof fn);
    const int got = fn();
    printf("%s: code made at run time ran, gave %d\n", arch, got);
    return got == 42 ? 0 : 1;
}
