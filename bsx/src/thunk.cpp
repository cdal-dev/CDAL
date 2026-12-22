// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "thunk.hpp"
#include "last_error.hpp"

#include <cstring>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace bsx {
namespace {

void put64(std::vector<std::uint8_t>& code, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) code.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

// The code starts 16 bytes in: callers built with -fsanitize=function read the bytes before a
// function they call through a pointer, which must exist and must not look like its marker.
constexpr std::size_t kLead = 16;

void* executable_copy(std::vector<std::uint8_t> code, std::size_t fn_bytes) {
#if defined(_WIN32)
    // Pad before UNWIND_INFO to 4-byte alignment; BeginAddress/EndAddress cover the code after kLead.
    while ((code.size() & 3u) != 0) code.push_back(0xCC);
    const std::size_t unwind_off = kLead + code.size();
    const std::uint8_t unwind[] = {
        0x01,       // Version 1, flags 0
        0x0D,       // SizeOfProlog (0..0x0D)
        0x06,       // CountOfCodes
        0x00,       // FrameRegister 0
        0x0D, 0x01, // sub rsp, 0xA8: UWOP_ALLOC_LARGE (info=0)
        0x15, 0x00, // 0xA8 / 8 = 21
        0x06, 0x10, // push rcx
        0x05, 0x20, // push rdx
        0x04, 0x80, // push r8
        0x02, 0x90, // push r9
    };
    const std::size_t fn_table_off = unwind_off + sizeof(unwind);
    std::vector<std::uint8_t> full;
    full.reserve(fn_table_off + sizeof(RUNTIME_FUNCTION));
    full.insert(full.end(), kLead, 0xCC);
    full.insert(full.end(), code.begin(), code.end());
    full.insert(full.end(), unwind, unwind + sizeof(unwind));
    RUNTIME_FUNCTION rf{};
    rf.BeginAddress = static_cast<DWORD>(kLead);
    rf.EndAddress = static_cast<DWORD>(kLead + fn_bytes);
    rf.UnwindData = static_cast<DWORD>(unwind_off);
    const auto* rfb = reinterpret_cast<const std::uint8_t*>(&rf);
    full.insert(full.end(), rfb, rfb + sizeof(rf));

    void* p = ::VirtualAlloc(nullptr, full.size(), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!p) return nullptr;
    std::memcpy(p, full.data(), full.size());
    DWORD old = 0;
    if (!::VirtualProtect(p, full.size(), PAGE_EXECUTE_READ, &old)) {
        ::VirtualFree(p, 0, MEM_RELEASE);
        return nullptr;
    }
    ::FlushInstructionCache(::GetCurrentProcess(), p, full.size());
    if (!::RtlAddFunctionTable(reinterpret_cast<PRUNTIME_FUNCTION>(static_cast<std::uint8_t*>(p) + fn_table_off), 1,
                               reinterpret_cast<DWORD64>(p))) {
        ::VirtualFree(p, 0, MEM_RELEASE);
        return nullptr;
    }
    return static_cast<std::uint8_t*>(p) + kLead;
#else
    (void)fn_bytes;
    code.insert(code.begin(), kLead, 0xCC);
    void* p = ::mmap(nullptr, code.size(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return nullptr;
    std::memcpy(p, code.data(), code.size());
    if (::mprotect(p, code.size(), PROT_READ | PROT_EXEC) != 0) {
        ::munmap(p, code.size());
        return nullptr;
    }
    return static_cast<std::uint8_t*>(p) + kLead;
#endif
}

// The game function runs next, on this thread: it must see the caller's LastError.
void BSX_MSABI notify_keeping_last_error(void* user, const std::uint64_t* args, NotifyFn notify) {
    LastError last_error;
    notify(user, args);
}

}  // namespace

void* make_notify_thunk(NotifyFn notify, void* user, void* const* original) {
    if (!notify || !original) return nullptr;
    // At entry rsp is 8 mod 16. Four pushes keep it there, and 0xA8 more aligns it to 0 mod 16:
    // [rsp+0x00] shadow space, [rsp+0x20..0x7F] xmm0-xmm5, [rsp+0x80..0x9F] rax/r10/r11/rflags,
    // [rsp+0xA8] rcx rdx r8 r9 (same args[0..9] ABI layout as thunk.hpp documents).
    std::vector<std::uint8_t> code = {
        0x41, 0x51,                                      // +0x00 push r9
        0x41, 0x50,                                      // +0x02 push r8
        0x52,                                            // +0x04 push rdx
        0x51,                                            // +0x05 push rcx
        0x48, 0x81, 0xEC, 0xA8, 0x00, 0x00, 0x00,        // +0x06 sub rsp, 0xA8  (prolog ends at +0x0D)
        0x48, 0x89, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00,  // mov [rsp+0x80], rax
        0x4C, 0x89, 0x94, 0x24, 0x88, 0x00, 0x00, 0x00,  // mov [rsp+0x88], r10
        0x4C, 0x89, 0x9C, 0x24, 0x90, 0x00, 0x00, 0x00,  // mov [rsp+0x90], r11
        0x9C,                                            // pushfq
        0x58,                                            // pop rax
        0x48, 0x89, 0x84, 0x24, 0x98, 0x00, 0x00, 0x00,  // mov [rsp+0x98], rax
        0xF3, 0x0F, 0x7F, 0x44, 0x24, 0x20,              // movdqu [rsp+0x20], xmm0
        0xF3, 0x0F, 0x7F, 0x4C, 0x24, 0x30,              // movdqu [rsp+0x30], xmm1
        0xF3, 0x0F, 0x7F, 0x54, 0x24, 0x40,              // movdqu [rsp+0x40], xmm2
        0xF3, 0x0F, 0x7F, 0x5C, 0x24, 0x50,              // movdqu [rsp+0x50], xmm3
        0xF3, 0x0F, 0x7F, 0x64, 0x24, 0x60,              // movdqu [rsp+0x60], xmm4
        0xF3, 0x0F, 0x7F, 0x6C, 0x24, 0x70,              // movdqu [rsp+0x70], xmm5
        0x48, 0x8D, 0x94, 0x24, 0xA8, 0x00, 0x00, 0x00,  // lea rdx, [rsp+0xA8]
    };
    code.insert(code.end(), {0x48, 0xB9});  // mov rcx, user
    put64(code, reinterpret_cast<std::uint64_t>(user));
    code.insert(code.end(), {0x49, 0xB8});  // mov r8, notify
    put64(code, reinterpret_cast<std::uint64_t>(notify));
    code.insert(code.end(), {0x48, 0xB8});  // mov rax, notify_keeping_last_error
    put64(code, reinterpret_cast<std::uint64_t>(&notify_keeping_last_error));
    code.insert(code.end(), {
        0xFF, 0xD0,                                      // call rax
        0xF3, 0x0F, 0x6F, 0x44, 0x24, 0x20,              // movdqu xmm0, [rsp+0x20]
        0xF3, 0x0F, 0x6F, 0x4C, 0x24, 0x30,              // movdqu xmm1, [rsp+0x30]
        0xF3, 0x0F, 0x6F, 0x54, 0x24, 0x40,              // movdqu xmm2, [rsp+0x40]
        0xF3, 0x0F, 0x6F, 0x5C, 0x24, 0x50,              // movdqu xmm3, [rsp+0x50]
        0xF3, 0x0F, 0x6F, 0x64, 0x24, 0x60,              // movdqu xmm4, [rsp+0x60]
        0xF3, 0x0F, 0x6F, 0x6C, 0x24, 0x70,              // movdqu xmm5, [rsp+0x70]
        0x48, 0x8B, 0x84, 0x24, 0x98, 0x00, 0x00, 0x00,  // mov rax, [rsp+0x98]
        0x50,                                            // push rax
        0x9D,                                            // popfq
        0x4C, 0x8B, 0x9C, 0x24, 0x90, 0x00, 0x00, 0x00,  // mov r11, [rsp+0x90]
        0x4C, 0x8B, 0x94, 0x24, 0x88, 0x00, 0x00, 0x00,  // mov r10, [rsp+0x88]
        0x48, 0x8B, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00,  // mov rax, [rsp+0x80]
        0x48, 0x81, 0xC4, 0xA8, 0x00, 0x00, 0x00,        // add rsp, 0xA8
        0x59,                                            // pop rcx
        0x5A,                                            // pop rdx
        0x41, 0x58,                                      // pop r8
        0x41, 0x59,                                      // pop r9
        0x50,                                            // push rax
        0x48, 0xB8,                                      // mov rax, original
    });
    put64(code, reinterpret_cast<std::uint64_t>(original));
    code.insert(code.end(), {
        0x48, 0x8B, 0x00,                                // mov rax, [rax]
        0x48, 0x87, 0x04, 0x24,                          // xchg [rsp], rax
        0xC3,                                            // ret
    });
    return executable_copy(code, code.size());
}

}  // namespace bsx
