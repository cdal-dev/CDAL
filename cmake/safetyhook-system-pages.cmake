# Patch step for SafetyHook v0.7.0 (FetchContent PATCH_COMMAND in CMakeLists.txt).
#
# While SafetyHook writes a hook, trap_threads() makes the target's page (and the
# trampoline's) non-executable, so another thread that runs into it faults and is moved.
# The thread writing the hook keeps running too: it returns through VirtualProtect's body
# in kernelbase.dll and NtProtectVirtualMemory in ntdll.dll, and takes C runtime locks. If
# the hooked function shares a page with that code, the writing thread faults on its own
# page and the trap handler resumes it on the same fault forever. SafetyHook only checks
# the first 0x20 bytes at &VirtualProtect, which in a DLL is kernel32's stub, not the body.
# Windows update KB5132061 (build 26100.9974) put kernelbase!Sleep on VirtualProtect's page,
# so hooking Sleep hung the game at start-up.
#
# The patch keeps both pages executable when either lies in one of those modules, as
# SafetyHook already does for a target inside the hooking module itself.
#
# A second patch evicts stale traps, and a third (CDAL patch: trap handler) limits the handler to the faults
# trap_threads() causes. SafetyHook keeps every hook's trap for good and answered any access violation on a
# trapped page with "try again": a mod or the game writing to a read-only code page that also holds a hook
# froze that thread for ever, with no crash and no report. It now only takes execute faults, and lets a
# thread try again only while the page is being written or is executable. trap_threads() also ran the
# write when VirtualProtect had failed; now it does not, and src/cdal_hooks.cpp sees the bytes unchanged.
#
# Run as: cmake -DSAFETYHOOK_SOURCE=<source dir> -P safetyhook-system-pages.cmake
# It is idempotent, and it stops the build if SafetyHook's code has moved, so a SafetyHook
# update has to look at this again.

if(NOT SAFETYHOOK_SOURCE)
    message(FATAL_ERROR "safetyhook-system-pages.cmake: pass -DSAFETYHOOK_SOURCE=<dir>")
endif()
set(file "${SAFETYHOOK_SOURCE}/src/os.windows.cpp")
file(READ "${file}" text)
string(REPLACE "\r\n" "\n" text "${text}")  # git may check it out with CRLF

set(marker "CDAL patch: system pages")
string(FIND "${text}" "${marker}" already)
if(already EQUAL -1)
    set(helper_anchor [=[static std::mutex virtual_protect_mutex;]=])
    set(helper [=[// CDAL patch: system pages (cmake/safetyhook-system-pages.cmake in CDAL).
// Modules whose code the hooking thread itself runs while trap_threads() has a page
// non-executable: VirtualProtect's body (kernelbase.dll, behind kernel32's stub),
// NtProtectVirtualMemory and the exception dispatcher (ntdll.dll), and the C and C++
// runtimes. A page in one of them must stay executable while it is written.
static bool cdal_runs_while_trapping(void* allocation_base) {
    static const wchar_t* const names[] = {L"ntdll.dll", L"kernelbase.dll", L"kernel32.dll", L"ucrtbase.dll",
        L"ucrtbased.dll", L"vcruntime140.dll", L"vcruntime140d.dll", L"vcruntime140_1.dll", L"vcruntime140_1d.dll",
        L"msvcp140.dll", L"msvcp140d.dll", L"msvcrt.dll"};

    if (allocation_base == nullptr) {
        return false;
    }

    for (auto* name : names) {
        auto* module = GetModuleHandleW(name);

        if (module != nullptr && reinterpret_cast<void*>(module) == allocation_base) {
            return true;
        }
    }

    return false;
}

static std::mutex virtual_protect_mutex;]=])

    set(check_anchor [=[    if (!(from_page_end < vp_start || vp_end < from_page_start)) {
        new_protect = PAGE_EXECUTE_READWRITE;
    }
]=])
    set(check [=[    if (!(from_page_end < vp_start || vp_end < from_page_start)) {
        new_protect = PAGE_EXECUTE_READWRITE;
    }

    // CDAL patch: system pages. &VirtualProtect above is kernel32's stub; the body that runs
    // is elsewhere, so check the modules themselves, for the target and the trampoline.
    if (cdal_runs_while_trapping(from_mbi.AllocationBase) || cdal_runs_while_trapping(to_mbi.AllocationBase)) {
        new_protect = PAGE_EXECUTE_READWRITE;
    }
]=])

    foreach(anchor IN ITEMS helper_anchor check_anchor)
        string(FIND "${text}" "${${anchor}}" at)
        if(at EQUAL -1)
            message(FATAL_ERROR "safetyhook-system-pages.cmake: ${file} no longer has the code this patch changes "
                                "(${anchor}). SafetyHook was updated: check trap_threads() and update the patch.")
        endif()
    endforeach()

    string(REPLACE "${helper_anchor}" "${helper}" text "${text}")
    string(REPLACE "${check_anchor}" "${check}" text "${text}")
endif()

set(crt_anchor [=[L"vcruntime140.dll", L"vcruntime140_1.dll", L"msvcp140.dll"};]=])
string(FIND "${text}" "${crt_anchor}" crt_old)
if(NOT crt_old EQUAL -1)
    string(REPLACE "${crt_anchor}" [=[L"ucrtbased.dll",
        L"vcruntime140.dll", L"vcruntime140d.dll", L"vcruntime140_1.dll", L"vcruntime140_1d.dll",
        L"msvcp140.dll", L"msvcp140d.dll", L"msvcrt.dll"};]=] text "${text}")
endif()

set(trap_marker "CDAL patch: trap reuse cleanup")
string(FIND "${text}" "${trap_marker}" trap_already)
if(trap_already EQUAL -1)
    set(trap_anchor [=[        m_traps.insert_or_assign(from, std::move(info));]=])
    string(FIND "${text}" "${trap_anchor}" trap_at)
    if(trap_at EQUAL -1)
        message(FATAL_ERROR "safetyhook-system-pages.cmake: ${file} no longer has add_trap anchor.")
    endif()
    string(REPLACE "${trap_anchor}" [=[        // CDAL patch: trap reuse cleanup. Evict stale traps overlapping either endpoint (e.g. reused trampolines).
        for (auto it = m_traps.begin(); it != m_traps.end();) {
            const auto& e = it->second;
            const bool overlap_from = from < e.from + e.len && e.from < from + len;
            const bool overlap_to = to < e.from + e.len && e.from < to + len;
            if (overlap_from || overlap_to) {
                it = m_traps.erase(it);
            } else {
                ++it;
            }
        }
        m_traps.insert_or_assign(from, std::move(info));]=] text "${text}")
endif()

set(handler_marker "CDAL patch: trap handler")
string(FIND "${text}" "${handler_marker}" handler_already)
if(handler_already EQUAL -1)
    set(handler_old [=[
        std::scoped_lock lock{mutex};
        auto* faulting_address = reinterpret_cast<uint8_t*>(exp->ExceptionRecord->ExceptionInformation[1]);
        auto* trap = instance->find_trap(faulting_address);

        if (trap == nullptr) {
            if (instance->find_trap_page(faulting_address) != nullptr) {
                return EXCEPTION_CONTINUE_EXECUTION;
            } else {
                return EXCEPTION_CONTINUE_SEARCH;
            }
        }
]=])
    set(handler_new [=[
        // CDAL patch: trap handler. Trapped pages stay readable and writable, so trap_threads() only ever
        // causes execute faults (8). A bad read or write there is somebody else's, and trying it again
        // would fault for ever.
        if (exp->ExceptionRecord->NumberParameters < 2 || exp->ExceptionRecord->ExceptionInformation[0] != 8) {
            return EXCEPTION_CONTINUE_SEARCH;
        }

        std::scoped_lock lock{mutex};

        if (instance == nullptr) {
            return EXCEPTION_CONTINUE_SEARCH;
        }

        auto* faulting_address = reinterpret_cast<uint8_t*>(exp->ExceptionRecord->ExceptionInformation[1]);
        auto* trap = instance->find_trap(faulting_address);

        if (trap == nullptr) {
            return instance->can_try_again(faulting_address) ? EXCEPTION_CONTINUE_EXECUTION
                                                             : EXCEPTION_CONTINUE_SEARCH;
        }
]=])
    set(moved_old [=[
        for (size_t i = 0; i < trap->len; i++) {
            fix_ip(ctx, trap->from + i, trap->to + i);
        }

        return EXCEPTION_CONTINUE_EXECUTION;
]=])
    set(moved_new [=[
        // CDAL patch: trap handler. A patch's trap maps every address to itself, so nothing moves.
#if SAFETYHOOK_ARCH_X86_64
        const auto before = ctx->Rip;
#elif SAFETYHOOK_ARCH_X86_32
        const auto before = ctx->Eip;
#endif

        for (size_t i = 0; i < trap->len; i++) {
            fix_ip(ctx, trap->from + i, trap->to + i);
        }

#if SAFETYHOOK_ARCH_X86_64
        const bool moved = ctx->Rip != before;
#elif SAFETYHOOK_ARCH_X86_32
        const bool moved = ctx->Eip != before;
#endif
        return moved || instance->can_try_again(faulting_address) ? EXCEPTION_CONTINUE_EXECUTION
                                                                  : EXCEPTION_CONTINUE_SEARCH;
]=])
    set(active_old [=[
    void add_trap(uint8_t* from, uint8_t* to, size_t len) {
]=])
    set(active_new [=[
    // CDAL patch: trap handler. The pages trap_threads() is writing right now; one write at a time.
    void set_active(uint8_t* from, uint8_t* to, size_t len) {
        m_active_from = from;
        m_active_to = to;
        m_active_len = len;
    }

    bool in_active_page(uint8_t* address) const {
        auto in = [&](uint8_t* p) {
            return address >= align_down(p, 0x1000) && address < align_up(p + m_active_len, 0x1000);
        };
        return m_active_len != 0 && (in(m_active_from) || in(m_active_to));
    }

    // Running a trapped page again only helps while it is being written, or when it is executable by now.
    bool can_try_again(uint8_t* address) {
        return in_active_page(address) ||
               (find_trap_page(address) != nullptr && vm_query(address).value_or(VmBasicInfo{}).access.execute);
    }

    void add_trap(uint8_t* from, uint8_t* to, size_t len) {
]=])
    set(fields_old [=[
    std::map<uint8_t*, TrapInfo> m_traps;
]=])
    set(fields_new [=[
    std::map<uint8_t*, TrapInfo> m_traps;
    uint8_t* m_active_from{};
    uint8_t* m_active_to{};
    size_t m_active_len{};
]=])
    set(threads_old [=[
    if (!TrapManager::is_destructed) {
        std::scoped_lock lock{TrapManager::mutex};

        if (TrapManager::instance == nullptr) {
            TrapManager::instance = std::make_unique<TrapManager>();
        }

        TrapManager::instance->add_trap(from, to, len);
    }

    // Make sure we aren't working on a different address in the same memory page on a different thread.
    std::scoped_lock vp_lock{virtual_protect_mutex};

    DWORD from_protect;
    DWORD to_protect;

    VirtualProtect(from, len, new_protect, &from_protect);
    VirtualProtect(to, len, new_protect, &to_protect);

    if (run_fn) {
        run_fn();
    }

    VirtualProtect(to, len, to_protect, &to_protect);
    VirtualProtect(from, len, from_protect, &from_protect);
}
]=])
    set(threads_new [=[
    // Make sure we aren't working on a different address in the same memory page on a different thread.
    // CDAL patch: trap handler. Taken before the trap is added, so only one write is active at a time.
    std::scoped_lock vp_lock{virtual_protect_mutex};

    if (!TrapManager::is_destructed) {
        std::scoped_lock lock{TrapManager::mutex};

        if (TrapManager::instance == nullptr) {
            TrapManager::instance = std::make_unique<TrapManager>();
        }

        TrapManager::instance->add_trap(from, to, len);
        TrapManager::instance->set_active(from, to, len);
    }

    DWORD from_protect = 0;
    DWORD to_protect = 0;
    DWORD ignored = 0;
    auto unprotect = [&](DWORD protect) {
        if (VirtualProtect(from, len, protect, &from_protect) == FALSE) {
            return false;
        }
        if (VirtualProtect(to, len, protect, &to_protect) == FALSE) {
            VirtualProtect(from, len, from_protect, &ignored);
            return false;
        }
        return true;
    };

    // CDAL patch: trap handler. Nothing is written when the pages could not be made writable.
    if (unprotect(new_protect) || (new_protect != PAGE_EXECUTE_READWRITE && unprotect(PAGE_EXECUTE_READWRITE))) {
        if (run_fn) {
            run_fn();
        }

        VirtualProtect(to, len, to_protect, &ignored);
        VirtualProtect(from, len, from_protect, &ignored);
    }

    if (!TrapManager::is_destructed) {
        std::scoped_lock lock{TrapManager::mutex};

        if (TrapManager::instance != nullptr) {
            TrapManager::instance->set_active(nullptr, nullptr, 0);
        }
    }
}
]=])
    foreach(part IN ITEMS handler moved active fields threads)
        string(FIND "${text}" "${${part}_old}" at)
        if(at EQUAL -1)
            message(FATAL_ERROR "safetyhook-system-pages.cmake: ${file} no longer has the code this patch changes "
                                "(${part}_old). SafetyHook was updated: check trap_handler() and trap_threads().")
        endif()
        string(REPLACE "${${part}_old}" "${${part}_new}" text "${text}")
    endforeach()
endif()

file(WRITE "${file}" "${text}")
message(STATUS "SafetyHook: applied CDAL patches to ${file}")
