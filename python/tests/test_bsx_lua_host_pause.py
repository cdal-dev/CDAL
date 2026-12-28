"""Static guard ensuring Lua-callable C++ host bindings wrap OS, Win32, and filesystem work in Watchdog::HostPause."""
import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BSX_LUA = REPO / "bsx" / "lua"

WIN32_OR_OS_RE = re.compile(
    r"\b(?:EnumWindows|EnumDisplaySettingsW|GetClientRect|GetSystemMetrics|GetForegroundWindow|"
    r"GetWindowThreadProcessId|OpenClipboard|GetClipboardData|SetClipboardData|"
    r"K32GetProcessMemoryInfo|GlobalMemoryStatusEx|GetCursorPos|ScreenToClient|"
    r"GetAsyncKeyState|CreateFileW|ReadFile|WriteFile|MoveFileExW)\b"
)
FS_RE = re.compile(
    r"(?:(?:->|script_data\(\w+\)\.)(?:read|read_source|write|write_settings|exists|list|remove|mkdir|sizes|replaced_size)\()"
)
FUNC_HDR_RE = re.compile(
    r"(?m)^(?:static\s+|__declspec\([^)]*\)\s+|inline\s+)*"
    r"(?:int|bool|void|std::string|uint64_t|LocaleState)\s+"
    r"([A-Za-z0-9_:<>]+)\s*\([^;{}]*\)\s*(?:noexcept\s*)?\{"
)

# Non-Lua setup/teardown or non-blocking helpers explicitly outside script callbacks:
ALLOW_NON_CALLBACK = {
    "stop_memory_trim_worker",   # Runtime destructor / worker stop outside script callback
    "run_memory_trim_worker",    # Background OS worker thread
    "Script::stop",              # Script teardown/unsubscribe cleanup
    "Runtime::load",             # Initial script load/approval outside frame callbacks
    "update_ini_file_entries",   # Host approval INI writer outside script callbacks
    "refresh_script_localized_name",  # Host sidebar label refresh outside script callbacks
    "apply_autoload_tweaks",     # Startup/load-time pack loader
    "resolve_process_window",    # Verified below: only called inside HostPause callers
    "query_process_memory",      # Verified below: only called inside HostPause callers or background worker
    "is_process_window_focused", # Verified below: only called inside HostPause callers
    "queue_write",               # Verified below: only called by io() inside its HostPause
    "reload_catalog_for_language",  # Verified below: called under HostPause (build_catalog_from_lua) or host load
}

VERIFIED_CALLER_HELPERS = {
    ("sandbox.cpp", "queue_write"): {"io"},
    ("modules.cpp", "resolve_process_window"): {"lua_system_info"},
    ("modules.cpp", "query_process_memory"): {"run_memory_trim_worker", "lua_memory_info", "lua_memory_trim"},
    ("modules.cpp", "is_process_window_focused"): {"lua_memory_info", "lua_system_info"},
}

# Lua-callable bindings that delegate their OS/FS work to helpers that acquire Watchdog::HostPause internally.
DELEGATED_HOST_PAUSE = {
    "read": "io",
    "write": "io",
    "config_save": "apply_config_save",
    "push_active_language_pair": "Watchdog::HostPause",
}


def _extract_functions(path: Path) -> list[tuple[str, int, str, str]]:
    text = path.read_text(encoding="utf-8", errors="replace")
    out: list[tuple[str, int, str, str]] = []
    for m in FUNC_HDR_RE.finditer(text):
        header = m.group(0)
        name = m.group(1)
        start = m.end() - 1
        depth = 0
        i = start
        n = len(text)
        while i < n:
            ch = text[i]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    line = text[: m.start()].count("\n") + 1
                    out.append((name, line, header, text[start : i + 1]))
                    break
            i += 1
    return out


def test_lua_os_and_fs_bindings_wrap_work_in_watchdog_host_pause():
    files = ["modules.cpp", "i18n.cpp", "ui.cpp", "sandbox.cpp", "audio_module.cpp", "bus.cpp"]
    all_funcs: dict[str, str] = {}
    extracted = []
    for rel in files:
        for item in _extract_functions(BSX_LUA / rel):
            name, _, _, body = item
            all_funcs[name] = body
            extracted.append((rel, *item))

    missing: list[str] = []
    for rel, name, line, header, body in extracted:
        if name in ALLOW_NON_CALLBACK:
            continue
        has_os_or_fs = bool(WIN32_OR_OS_RE.search(body) or FS_RE.search(body))
        if not has_os_or_fs:
            continue
        if "Watchdog::HostPause" in body:
            continue
        helper = DELEGATED_HOST_PAUSE.get(name)
        if helper and helper in all_funcs and "Watchdog::HostPause" in all_funcs[helper]:
            continue
        missing.append(f"{rel}:{line} {name} (missing Watchdog::HostPause)")

    assert not missing, "Unpaused OS/FS calls in bsx/lua:\n" + "\n".join(missing)

    for (rel, helper_name), allowed_callers in VERIFIED_CALLER_HELPERS.items():
        for r2, fname, line, _, body in extracted:
            if r2 != rel or fname == helper_name:
                continue
            if f"{helper_name}(" in body:
                assert fname in allowed_callers, f"{rel}:{line} {fname} calls {helper_name} outside allowed paused callers"
                if fname != "run_memory_trim_worker":
                    assert "Watchdog::HostPause" in body, f"{rel}:{line} {fname} calls {helper_name} without Watchdog::HostPause"


def test_lua_system_info_caches_monitor_hz():
    text = (BSX_LUA / "modules.cpp").read_text(encoding="utf-8", errors="replace")
    idx = text.find("int lua_system_info(lua_State* L)")
    assert idx != -1
    snippet = text[idx : idx + 2800]
    assert "Watchdog::HostPause" in snippet
    assert "cached_monitor_hz" in snippet
    assert snippet.count("EnumDisplaySettingsW") == 1
