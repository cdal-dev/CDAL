# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
"""Build a C author's copy of the SDK starter and replace live logic on Windows."""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

bsx = Path(__file__).resolve().parents[2]


def wait_for(process, log, message):
    until = time.monotonic() + 10
    while time.monotonic() < until:
        if log.exists():
            text = log.read_text(encoding="utf-8", errors="replace")
            if message in text:
                return text
        if process.poll() is not None:
            raise RuntimeError(f"Starter exited with {process.returncode}")
        time.sleep(0.1)
    raise RuntimeError(f"Missing log message: {message}")


def pdb_name(build):
    """The PDB name the last link of the live DLL was given (a Release build writes no PDB). None: not MSVC."""
    if (build / "ReloadStarter_logic.vcxproj").exists():
        logs = (build / "ReloadStarter_logic.dir").rglob("link.command.1.tlog")
        text = "".join(p.read_text(encoding="utf-16") for p in logs)
    elif (build / "ReloadStarter_pdb/ReloadStarter.rsp").exists():
        text = (build / "ReloadStarter_pdb/ReloadStarter.rsp").read_text(encoding="utf-8")
    else:
        return None
    names = re.findall(r"ReloadStarter\.[0-9a-f]{8,32}\.pdb", text, re.IGNORECASE)
    assert names, f"The live link has no PDB name of its own: {text}"
    return names[-1]


def run_sdk(root, cmake, generator, platform, config, runner, report_runner, hud_runner):
    sdk, build, game = root / "SDK copy", root / "build", root / "test game"
    plugins = game / "BSX/plugins"
    folder = plugins / "ReloadStarter"
    pending = folder / "ReloadStarter.next.dll"
    host = plugins / "ReloadStarter.dll"
    source = sdk / "bsx/examples/reload_starter"
    shutil.copytree(bsx / "include", sdk / "bsx/include")
    shutil.copytree(bsx / "examples/reload_starter", source)
    for name in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
        shutil.copyfile(bsx.parent / name, sdk / name)

    args = ["-G", generator, f"-DCMAKE_BUILD_TYPE={config}"]
    if platform:
        args += ["-A", platform]
    subprocess.run([cmake, "-S", source, "-B", build, *args, f"-DBSX_RELOAD_PLUGINS={plugins}"], check=True)
    make = [cmake, "--build", build, "--config", config, "--target"]
    publish = [*make, "ReloadStarter_reload"]
    subprocess.run([*make, "ReloadStarter"], check=True)
    assert not plugins.exists(), "A normal build wrote to the game"
    subprocess.run([*make, "ReloadStarter_install"], check=True)
    assert list(plugins.glob("*.dll")) == [host]
    assert (folder / "LICENSE").is_file() and (folder / "THIRD_PARTY_NOTICES.md").is_file()
    first = folder / "ReloadStarter.A.dll"
    original = host.read_bytes(), first.read_bytes()

    log = game / "bsx.log"
    with subprocess.Popen([runner], cwd=root) as process:
        try:
            wait_for(process, log, "points=20 updates=1")
            logic = source / "logic.c"
            logic.write_text(logic.read_text(encoding="utf-8").replace("* 10u", "* 20u"), encoding="utf-8")
            # An attached debugger holds the PDB of the build it saw: the next build uses another name.
            name = pdb_name(build)
            held = [open(p, "rb") for p in (build / "ReloadStarter_pdb").glob("*.pdb")]
            subprocess.run(publish, check=True, timeout=40)
            if name:
                assert pdb_name(build) != name
                assert held or config not in ("Debug", "RelWithDebInfo"), "The build wrote no PDB"
            for f in held:
                f.close()
            text = wait_for(process, log, "#2 [1] DLL A unloaded. Ready.")
            assert re.search(r"points=40 updates=([2-9]|\d{2,})\b", text), text
            assert not pending.exists() and (folder / "ReloadStarter.1.dll").read_bytes() != original[1]
            assert (host.read_bytes(), first.read_bytes()) == original

            # MSBuild can overlook headers under Temp and silently republish
            # the previous DLL. Change only the schema, then recover in place.
            header = source / "model.h"
            model = header.read_bytes()
            revised = model.replace(b"BSX_RELOAD_MODEL(Score, 1)", b"BSX_RELOAD_MODEL(Score, 2)")
            assert revised != model
            header.write_bytes(revised)
            subprocess.run(publish, check=True, timeout=40)
            wait_for(process, log, "Check model, version and owner. Previous DLL kept.")
            header.write_bytes(model)
            subprocess.run(publish, check=True, timeout=40)
            wait_for(process, log, "#3 [2] DLL 1 unloaded. Ready.")
            assert (host.read_bytes(), first.read_bytes()) == original
        except BaseException:
            if log.exists():
                print(log.read_text(encoding="utf-8", errors="replace")[-2000:])
            raise
        finally:
            (game / "done").touch()
            try:
                code = process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                raise
            if code:
                raise RuntimeError(f"The starter exited with {code}")

    pending.write_bytes(b"already queued")
    result = subprocess.run(publish, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert result.returncode and b"still pending" in result.stdout, result.stdout
    assert pending.read_bytes() == b"already queued"

    # Rebuild an existing overlay's layout and event handler, then exercise
    # the complete A -> B -> development slot -> A path on the real loader.
    report = sdk / "bsx/examples/combat_report"
    shutil.copytree(bsx / "examples/combat_report", report)
    report_build = root / "report build"
    subprocess.run([cmake, "-S", report, "-B", report_build, *args,
                    f"-DBSX_RELOAD_PLUGINS={plugins}"], check=True)
    make_report = [cmake, "--build", report_build, "--config", config, "--target"]
    subprocess.run([*make_report, "CombatReport_install"], check=True)
    # Preserve the older timestamp as a file manager or Copy-Item would.
    shutil.copy2(report / "variety.c", report / "skills.c")
    subprocess.run([*make_report, "CombatReport_reload"], check=True)
    companion = plugins / "CombatReport"
    subprocess.run([report_runner, plugins / "CombatReport.dll", companion / "CombatReport.A.dll",
                    companion / "CombatReport.B.dll", companion / "CombatReport.next.dll"],
                   cwd=root, check=True, timeout=30)

    # Recompile the same model with a brand new key and hook decision. Neither
    # the installed host nor either packaged companion sees this source change.
    hud = sdk / "bsx/examples/world_hud_live"
    shutil.copytree(bsx / "examples/world_hud_live", hud)
    hud_build = root / "hud build"
    subprocess.run([cmake, "-S", hud, "-B", hud_build, *args,
                    f"-DBSX_RELOAD_PLUGINS={plugins}"], check=True)
    make_hud = [cmake, "--build", hud_build, "--config", config, "--target"]
    subprocess.run([*make_hud, "WorldHudReload_install"], check=True)
    resident = plugins / "WorldHudReload.dll"
    original_hud = resident.read_bytes()
    edited = (hud / "alerts.cpp").read_text(encoding="utf-8").replace("? 20 : 0", "? 30 : 0")
    edited = edited.replace("    return 1;\n}", '''
    std::snprintf(text, sizeof(text), "Extra key %d", state.get("added", 7));
    bsx_live_text(&ui, text);
    return 1;
}''', 1)
    (hud / "basic.cpp").write_text(edited, encoding="utf-8")
    subprocess.run([*make_hud, "WorldHudReload_reload"], check=True)
    assert resident.read_bytes() == original_hud
    folder = plugins / "WorldHudReload"
    subprocess.run([hud_runner, resident, folder / "WorldHudReload.A.dll",
                    folder / "WorldHudReload.B.dll", folder / "WorldHudReload.next.dll"],
                   cwd=root, check=True, timeout=30)

    # Existing C++ projects often build with a PCH and unity enabled. Build a
    # clean release from the same starter as a SHARED library in such a project.
    cpp, ship, package = root / "existing mod", root / "ship", root / "package"
    cpp.mkdir()
    shutil.copyfile(source / "model.h", cpp / "model.h")
    for name in ("plugin", "logic"):
        shutil.copyfile(source / f"{name}.c", cpp / f"{name}.cpp")
    (cpp / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 3.21)
project(Existing LANGUAGES CXX)
add_library(My.Mod SHARED plugin.cpp)
target_precompile_headers(My.Mod PRIVATE <cstdio>)
include("${CDAL_SDK}/bsx/include/bsx/reload.cmake")
bsx_enable_reload(My.Mod LOGIC logic.cpp)
""", encoding="utf-8")
    subprocess.run([cmake, "-S", cpp, "-B", ship, *args, f"-DCDAL_SDK={sdk}",
                    "-DCMAKE_UNITY_BUILD=ON"], check=True)
    subprocess.run([cmake, "--build", ship, "--config", config, "--target", "My.Mod"], check=True)
    subprocess.run([cmake, "--install", ship, "--config", config, "--prefix", package,
                    "--component", "My.Mod"], check=True)
    installed = package / "BSX/plugins"
    assert {p.relative_to(installed).as_posix() for p in installed.rglob("*.dll")} == {
        "My.Mod.dll", "My.Mod/My.Mod.A.dll"
    }
    assert pending.read_bytes() == b"already queued"


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="SDK ", dir=Path.cwd()) as temp:
        run_sdk(Path(temp), *sys.argv[1:])
