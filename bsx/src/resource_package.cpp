// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "resource_provider.hpp"

// The game's side of BSX.ResourceProvider/1: the hooks on the game's package file functions. The
// tests build it with BSX_RESOURCE_OFFLINE_FIXTURE, without a game or a hook, on any 64-bit system.
#if defined(BSX_RESOURCE_OFFLINE_FIXTURE) || (defined(_WIN64) && defined(_MSC_VER) && defined(CDAL_HAS_HOOKS))
#include <cstddef>
#include <cstring>
#if !defined(BSX_RESOURCE_OFFLINE_FIXTURE)
#include <cdal/cdal.h>
#include <cdal/hooks.h>
#include <cdal/ids.h>
#include <windows.h>
#include <array>
#include <string>
#endif
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace bsx::resources {
namespace {
#if defined(_MSC_VER)
char byte_swap(volatile char* at, char value) noexcept { return _InterlockedExchange8(at, value); }
// Returns what was there: the swap happened if that is `expected`.
char byte_cas(volatile char* at, char value, char expected) noexcept {
    return _InterlockedCompareExchange8(at, value, expected);
}
#else
char byte_swap(volatile char* at, char value) noexcept { return __atomic_exchange_n(at, value, __ATOMIC_SEQ_CST); }
char byte_cas(volatile char* at, char value, char expected) noexcept {
    __atomic_compare_exchange_n(at, &expected, value, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
#endif

// Win64 package worker. Only the fields consumed here are described.
// No game allocation, file ownership, or task lifetime crosses the plugin ABI.
struct Name {
    const char* text;
    uint32_t length;
};
struct Descriptor {
    uint32_t offset, stored, decoded;
    uint8_t codec, group[3];
    uint32_t hash;
};
struct PackageFile {
    uint8_t unused[0x28];
    const Name* path;
    Descriptor info;
};
struct Job {
    uint8_t* status;
    uint8_t* task;
};
static_assert(sizeof(Descriptor) == 20 && offsetof(Descriptor, codec) == 12);
static_assert(offsetof(PackageFile, path) == 0x28 && offsetof(PackageFile, info) == 0x30);

using InfoFn = bool (*)(void*, const Name* const*, void*, Descriptor*);
using RawFn = bool (*)(Job*, const PackageFile*, void**, uint8_t*, uint32_t, uint32_t, uint32_t);
using SizeFn = bool (*)(void*, const Name* const*, uint64_t*);
using FindFn = bool (*)(void*, const Name* const*, uint8_t*, void**, uint32_t*);
using CreateNameFn = const Name* (*)(const char*);
using ReleaseNameFn = void (*)(const Name**);
struct Sink {
    void** vtable;
};
using EnumerateFn = void (*)(void*, const Name* const*, const char*, uint8_t, Sink*);
using EmitFn = void (*)(Sink*, const char*);
constexpr uint32_t virtual_offset = UINT32_MAX;
constexpr uint8_t plain = 1;
void* next_info = nullptr;
void* next_raw = nullptr;
void* next_size5 = nullptr;
void* next_size6 = nullptr;
void* next_find = nullptr;
void* next_list = nullptr;
CreateNameFn create_name = nullptr;
ReleaseNameFn release_name = nullptr;

// The game accepts a sentinel length. Bound the text walk in both cases,
// and never pass a Windows physical path to a provider.
struct Path {
    char text[path_limit + 1];
    size_t count = 0;

    bool assign(const Name* name, bool directory = false) noexcept {
        if (!name || !name->text) return false;
        const char* s = name->text;
        const size_t n = name->length;
        if (n != UINT32_MAX && n > path_limit + 1) return false;
        size_t i = 0;
        if (n && (*s == '/' || *s == '\\')) ++i;
        for (; i < n; ++i) {
            char c = s[i];
            if (!c) {
                if (n != UINT32_MAX && i + 1 != n) return false;
                break;
            }
            if (count == path_limit || c == ':' || static_cast<unsigned char>(c) < 32) return false;
            if (c == '\\') c = '/';
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
            text[count++] = c;
        }
        if (count && text[0] == '/') return false;
        if (directory && count && text[count - 1] != '/') {
            if (count == path_limit) return false;
            text[count++] = '/';
        }
        text[count] = '\0';
        return directory || count != 0;
    }
    std::string_view view() const noexcept { return {text, count}; }
};

bsx_resource_result lookup(const Name* const* name, bsx_resource_stat_v1& meta,
                           uint32_t& cookie) noexcept {
    Lease lease;
    if (!lease) return BSX_RES_MISS;
    Path path;
    bool valid_path = false;
    if (!guard([&] { valid_path = name && path.assign(*name); })) return BSX_RES_ERROR;
    if (!valid_path) return BSX_RES_MISS;
    const auto rc = lease.stat(path.view(), meta);
    if (rc == BSX_RES_HIT) cookie = lease.cookie();
    return rc;
}

bool find_entry(void* map, const Name* const* name, uint8_t* pack, void** directory,
                uint32_t* index) noexcept {
    // Only the two pure existence adapters omit every physical output.
    // Never invent an index that native code could use to address the PAZ.
    if (!pack && !directory && !index) {
        bsx_resource_stat_v1 meta{};
        uint32_t cookie = 0;
        const auto rc = lookup(name, meta, cookie);
        if (rc != BSX_RES_MISS) return rc == BSX_RES_HIT;
    }
    bool ok = false;
    return guard([&] { ok = reinterpret_cast<FindFn>(next_find)(map, name, pack, directory, index); }) && ok;
}

template<void** Next>
bool get_size(void* map, const Name* const* name, uint64_t* out) noexcept {
    bsx_resource_stat_v1 meta{};
    uint32_t cookie = 0;
    const auto rc = lookup(name, meta, cookie);
    if (rc != BSX_RES_MISS) {
        return out && guard([&] { *out = rc == BSX_RES_HIT ? meta.byte_length : UINT64_MAX; })
               && rc == BSX_RES_HIT;
    }
    bool ok = false;
    return guard([&] { ok = reinterpret_cast<SizeFn>(*Next)(map, name, out); }) && ok;
}

int emit_path(const bsx_resource_enum_entry_v1* e, void* context) {
    auto* sink = static_cast<Sink*>(context);
    reinterpret_cast<EmitFn>(sink->vtable[1])(sink, e->path_utf8);
    return 1;
}

void enumerate_paths(void* map, const Name* const* directory, const char* pattern,
                     uint8_t recursive, Sink* sink) noexcept {
    if (!guard([&] { reinterpret_cast<EnumerateFn>(next_list)(map, directory, pattern, recursive, sink); }))
        return;
    Lease lease;
    if (!lease || !sink || !directory || !pattern) return;
    Path prefix, filter;
    bool ok = false;
    if (!guard([&] {
        const Name wildcard{pattern, UINT32_MAX};
        ok = prefix.assign(*directory, true) && filter.assign(&wildcard) && sink->vtable && sink->vtable[1];
    }) || !ok) return;
    lease.enumerate(prefix.view(), filter.view(), recursive != 0, emit_path, sink);
}

bool read_info(void* map, const Name* const* name, void* archive, Descriptor* out) noexcept {
    const auto original = reinterpret_cast<InfoFn>(next_info);
    bsx_resource_stat_v1 meta{};
    uint32_t cookie = 0;
    const auto rc = lookup(name, meta, cookie);
    if (rc != BSX_RES_HIT && rc != BSX_RES_MISS) return false;
    bool ok = false;
    if (cookie && (meta.entry_flags & BSX_RES_ENTRY_FLAG_ADD)) {
        // OpenPackageFile needs a real archive wrapper even for a virtual
        // addition. Only borrow its group and PAZ name from a stock entry.
        // The worker retains the caller's original name at file+0x28.
        constexpr auto carrier = "gamedata/binarystaticinfo__/bin/iteminfo.staticinfoheader";
        const Name* anchor = nullptr;
        if (!guard([&] { anchor = create_name(carrier); }) || !anchor) return false;
        const bool returned = guard([&] { ok = original(map, &anchor, archive, out); });
        if (!guard([&] { release_name(&anchor); }) || !returned || !ok) return false;
    } else if (!guard([&] { ok = original(map, name, archive, out); }) || !ok) {
        return false;
    }
    if (!cookie) return true;
    if (!out) return false;
    return guard([&] {
        out->offset = virtual_offset;
        out->stored = out->decoded = static_cast<uint32_t>(meta.byte_length);
        out->codec = plain;
        out->hash = cookie;
    });
}

bool read_raw(Job* job, const PackageFile* file, void** temp, uint8_t* dst, uint32_t capacity,
              uint32_t size, uint32_t offset) noexcept {
    Descriptor desc{};
    if (!file || !guard([&] { desc = file->info; })) return false;
    // All unclaimed files take this path, even during publication and drain.
    if (desc.offset != virtual_offset || (desc.hash >> 16) != 0x4253u) {
        bool ok = false;
        return guard([&] { ok = reinterpret_cast<RawFn>(next_raw)(job, file, temp, dst, capacity, size, offset); }) && ok;
    }

    // Both workers have allocated the game's final destination at this
    // point. The plain codec never uses the temporary decompression buffer.
    Lease lease;
    Path path;
    bool named = false;
    const bool ready = lease && lease.claim(desc.hash) && desc.codec == plain &&
                       desc.stored == desc.decoded && offset <= desc.decoded &&
                       guard([&] { named = path.assign(file->path); }) && named;
    const uint32_t count = ready && !size ? desc.decoded - offset : size;
    bool ok = ready && count <= capacity && count <= desc.decoded - offset;
    AsyncJob request{};
    if (job) {
        // Slot12 has already moved the file into task+0x18. Mirror the
        // engine's immediate completion path. No queued OS request, event,
        // task pointer or buffer is retained after this call.
        bool usable = false;
        if (!guard([&] {
            if (!job->status || !job->task) return;
            request.status = reinterpret_cast<volatile char*>(job->status);
            request.initial = byte_cas(request.status, 0, 0);
            if (request.initial != 0 && request.initial != 1) return;
            byte_swap(reinterpret_cast<volatile char*>(job->task + 0x2b), 1);
            usable = true;
        }) || !usable) return false;
    }
    if (ok) ok = lease.read(path.view(), desc.decoded, offset, dst, count, job ? &request : nullptr) == BSX_RES_HIT;
    if (job && !guard([&] {
        // Never overwrite a terminal state published by the engine mid-read.
        if (byte_cas(request.status, ok ? 2 : 6, request.initial) != request.initial) ok = false;
        if (!ok) byte_swap(reinterpret_cast<volatile char*>(job->task + 0x2b), 0);
    })) return false;
    if (ok && count) lease.accepted(path.view(), count);
    return ok;
}

#if defined(BSX_RESOURCE_OFFLINE_FIXTURE)
// Standalone test executable only. Keep the actual job, descriptor, path,
// enumeration and provider code. No game address or hook is installed.
} // anonymous namespace
namespace fixture {
bool layout = true;
bool occupied = false;
}
const char* game_build() noexcept { return "fixture"; }
bool eligible() noexcept { return fixture::layout; }
bool competing() noexcept { return fixture::occupied; }
bool install() noexcept { return eligible() && !competing(); }
#else
constexpr uint32_t create_id = CDAL_ID_StringStorage_FromNulTerminated;
constexpr uint32_t release_id = CDAL_ID_StringStorage_Release;
constexpr uint32_t find_id = CDAL_ID_PackFileResourceMap_FindEntryIndex;
constexpr uint32_t size5_id = CDAL_ID_pa_GameResourceMap_Slot5;
constexpr uint32_t size6_id = CDAL_ID_pa_GameResourceMap_Slot6;
constexpr uint32_t list_id = CDAL_ID_PackFileResourceMap_EnumeratePaths;
constexpr uint32_t info_id = CDAL_ID_Unclassified_KCFunctionC;
constexpr uint32_t raw_id = CDAL_ID_pa_ResourceLoadWorker_Package_ReadRaw;
constexpr uint32_t sync_id = CDAL_ID_pa_ResourceLoadWorker_Package_ReadSync;
constexpr uint32_t async_id = CDAL_ID_pa_ResourceLoadWorker_Package_Slot12;
constexpr uint32_t allocate_id = CDAL_ID_pa_ResourceLoadWorker_Package_Slot4;
constexpr uint32_t open_id = CDAL_ID_pa_ResourceLoadWorker_Package_OpenPackageFile;

uintptr_t checked(uint32_t id) noexcept {
    cdal_entry_info e{};
    e.struct_size = sizeof(e);
    if (!cdal_build_supports(id, 1) || cdal_lookup(id, &e) != CDAL_OK || !e.ok ||
        e.kind != CDAL_KIND_FUNCTION ||
        (e.status != CDAL_STATUS_RESOLVED && e.status != CDAL_STATUS_VERIFIED)) return 0;
    return e.address;
}

template <size_t N> bool bytes(uintptr_t at, const uint8_t (&expected)[N]) noexcept {
    uint8_t actual[N]{};
    return cdal_read_original(at, actual, N, nullptr) == CDAL_OK && std::memcmp(expected, actual, N) == 0;
}

bool calls(uintptr_t site, uintptr_t target) noexcept {
    uint8_t code[5]{};
    if (cdal_read_original(site, code, sizeof(code), nullptr) != CDAL_OK || code[0] != 0xe8) return false;
    int32_t displacement;
    std::memcpy(&displacement, code + 1, sizeof(displacement));
    return static_cast<int64_t>(site + 5) + displacement == static_cast<int64_t>(target);
}

struct Target {
    uint32_t id;
    void* fn;
    void** next;
    cdal_hook_handle handle = 0;
};

// The function that reads tagged descriptors first, the one that tags them last. The registry
// stays unpublished until all hooks have been checked again as a unit.
std::array<Target, 6> targets{{
    {raw_id, reinterpret_cast<void*>(read_raw), &next_raw},
    {find_id, reinterpret_cast<void*>(find_entry), &next_find},
    {size5_id, reinterpret_cast<void*>(get_size<&next_size5>), &next_size5},
    {size6_id, reinterpret_cast<void*>(get_size<&next_size6>), &next_size6},
    {list_id, reinterpret_cast<void*>(enumerate_paths), &next_list},
    {info_id, reinterpret_cast<void*>(read_info), &next_info}
}};

// These are layout witnesses. No scan or hard-coded RVA can admit a build.
bool admitted() noexcept {
    if (cdal_api_version() < 7 || !cdal_build_matched() || !(cdal_build_flags() & CDAL_BUILD_BSX_CHECKED)) return false;
    const auto info = checked(info_id), raw = checked(raw_id);
    const auto sync = checked(sync_id), async = checked(async_id);
    const auto open = checked(open_id), allocate = checked(allocate_id);
    const auto create = checked(create_id), release = checked(release_id);
    const auto find = checked(find_id), size5 = checked(size5_id), size6 = checked(size6_id), list = checked(list_id);
    if (!info || !raw || !sync || !async || !open || !allocate || !create || !release ||
        !find || !size5 || !size6 || !list) return false;
    constexpr uint8_t create_start[]{0x40,0x56,0x48,0x83,0xec,0x20,0x48,0x8b,0xf1,0x48,0x85,0xc9};
    constexpr uint8_t release_start[]{0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20};
    constexpr uint8_t find_start[]{0x4c,0x89,0x4c,0x24,0x20,0x4c,0x89,0x44,0x24,0x18,0x48,0x89,0x4c,0x24,0x08};
    constexpr uint8_t size_start[]{0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x40,0x49,0x8b,0xd8};
    constexpr uint8_t list_start[]{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x48,0x89,0x7c,0x24,0x18};
    constexpr uint8_t list_sink[]{0x48,0x8b,0x85,0xc0,0x01,0,0,0x48,0x89,0x44,0x24,0x20,0x44,0x0f,0xb6,0xcf};
    if (!bytes(create, create_start) || !bytes(release, release_start) || !bytes(find, find_start) ||
        !bytes(size5, size_start) || !bytes(size6, size_start) || !bytes(list, list_start) ||
        !calls(size5 + 0x2f, find) || !calls(size6 + 0x2f, find) || !calls(info + 0x45, find) ||
        !bytes(list + 0xf8, list_sink) || !calls(list + 0x30a, release)) return false;
    constexpr uint8_t info_start[]{0x48,0x8b,0xc4,0x48,0x89,0x68,0x08,0x48,0x89,0x70,0x10,0x48,0x89,0x78,0x18};
    constexpr uint8_t raw_start[]{0x48,0x89,0x5c,0x24,0x08,0x4c,0x89,0x4c,0x24,0x20,0x4c,0x89,0x44,0x24,0x18};
    constexpr uint8_t read_flags[]{0x44,0x0f,0xb6,0x52,0x3c};
    constexpr uint8_t write_sizes[]{0x41,0x8b,0x45,0x04,0x41,0x89,0x06,0x41,0x8b,0x45,0x08,0x41,0x89,0x46,0x04};
    constexpr uint8_t path_field[]{0x48,0x8d,0x43,0x28};
    constexpr uint8_t copy_desc[]{0xc5,0xf8,0x10,0x45,0xef,0xc5,0xf8,0x11,0x43,0x30,0x8b,0x45,0xff,0x89,0x43,0x40};
    constexpr uint8_t size_select[]{0x0f,0xb6,0x42,0x3c,0xb9,0x38,0,0,0,0x24,0x0f,0x41,0xb9,0x34,0,0,0};
    constexpr uint8_t transfer_file[]{0x48,0x89,0x46,0x18,0x48,0x89,0x39,0xc6,0x46,0x38,0x01};
    if (!bytes(info, info_start) || !bytes(raw, raw_start) || !bytes(raw + 0x21, read_flags) ||
        !calls(open + 0x57, info) || !bytes(info + 0x118, write_sizes) ||
        !bytes(open + 0x292, path_field) || !bytes(open + 0x2c8, copy_desc) ||
        !bytes(allocate + 0x36, size_select) || !bytes(async + 0x236, transfer_file) ||
        !calls(sync + 0x48, raw) || !calls(async + 0x280, raw)) return false;
    return true;
}

bool exclusive() {
    // The ASI loader may not have called the other module yet. Check both
    // resident modules and the normal search locations before admission.
    if (::GetModuleHandleW(L"DmmRuntime.asi")) return false;
    std::wstring exe(32768, L'\0');
    const DWORD n = ::GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (!n || n >= exe.size()) return false;
    exe.resize(n);
    const auto slash = exe.rfind(L'\\');
    if (slash == std::wstring::npos) return false;
    exe.resize(slash + 1);
    for (const auto* rel : {L"DmmRuntime.asi", L"plugins\\DmmRuntime.asi",
                            L"scripts\\DmmRuntime.asi", L"update\\DmmRuntime.asi"}) {
        if (::GetFileAttributesW((exe + rel).c_str()) != INVALID_FILE_ATTRIBUTES) return false;
        const auto error = ::GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) return false;
    }
    // Before our hooks go in, nobody else may be on these functions. Once they are in, CDAL puts
    // other mods' hooks in the same chain, so only our own have to be there still.
    size_t ours = 0;
    for (const auto& t : targets) {
        if (!checked(t.id) || (t.handle && !*t.next)) return false;
        if (t.handle) ++ours;
    }
    if (ours && ours != targets.size()) return false;
    size_t seen = 0;
    const uint32_t count = cdal_hook_count();
    for (uint32_t i = 0; i < count; ++i) {
        cdal_hook_info info{};
        info.struct_size = sizeof(info);
        if (cdal_hook_at(i, &info) != CDAL_OK) return false; // the list changed under us
        for (const auto& t : targets) {
            const auto start = checked(t.id);
            if (info.target + 15 <= start || info.target >= start + 15) continue; // the bytes admitted() compares
            if (info.foreign && *info.foreign) return false;
            if (t.handle && info.handle == t.handle) ++seen;
            else if (!ours) return false;
        }
    }
    return seen == ours;
}
} // namespace

const char* game_build() noexcept { return cdal_build_name(); }

bool eligible() noexcept {
    bool ok = false;
    return guard([&] { ok = admitted(); }) && ok;
}

bool competing() noexcept {
    bool ok = false;
    return !guard([&] { ok = exclusive(); }) || !ok;
}

bool install() noexcept {
    if (competing()) return false;
    size_t installed = 0;
    for (const auto& t : targets) if (t.handle) ++installed;
    if (installed) return eligible(); // competing() has checked that all are in place
    // No descriptors are tagged until the registry publishes the first order.
    // The hooks stay after the last unregister, as pure pass-through, so that
    // stale tagged descriptors fail.
    cdal_hook_options opts{};
    opts.struct_size = sizeof(opts);
    opts.owner = "BSX.ResourceProvider";
    bool ok = false;
    if (guard([&] {
        create_name = reinterpret_cast<CreateNameFn>(checked(create_id));
        release_name = reinterpret_cast<ReleaseNameFn>(checked(release_id));
        if (!create_name || !release_name) return;
        for (auto& t : targets) {
            if (cdal_hook_function_id(t.id, t.fn, t.next, &opts, &t.handle) != CDAL_OK ||
                !t.handle || !*t.next) return;
        }
        ok = admitted() && exclusive();
    }) && ok) return true;
    for (auto it = targets.rbegin(); it != targets.rend(); ++it) {
        if (it->handle && cdal_unhook(it->handle) == CDAL_OK) it->handle = 0;
    }
    return false;
}
#endif // BSX_RESOURCE_OFFLINE_FIXTURE
} // namespace bsx::resources
#else
namespace bsx::resources {
const char* game_build() noexcept { return ""; }
bool eligible() noexcept { return false; }
bool competing() noexcept { return true; }
bool install() noexcept { return false; }
}
#endif
