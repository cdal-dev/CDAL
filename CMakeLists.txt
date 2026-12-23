cmake_minimum_required(VERSION 3.20)
project(CDAL VERSION 0.11.0 DESCRIPTION "Crimson Desert Address Library" LANGUAGES C CXX)

option(CDAL_BUILD_RUNTIME "Build the shared runtime (cdal.dll)" ON)
option(CDAL_BUILD_TOOLS "Build cdal-resolve (every platform), and cdal-dump, CDAL.Resolver.asi and the example plugin (Windows only)" ON)
option(CDAL_BUILD_TESTS "Build tests" ${PROJECT_IS_TOP_LEVEL})
option(CDAL_BUILD_HOOKS "Include the shared hook manager (hooks.h) in the runtime; fetches SafetyHook" ON)
option(CDAL_BUILD_BSX "Build the BSX plugin loader (BSX.asi on Windows) and its tests; needs the runtime" ON)
option(CDAL_BUILD_BSX_LUA "Build the optional BSX Lua host, plugin and offline tests (MSVC x64)" OFF)
option(CDAL_BUILD_BSX_OVERLAY "Build the optional BSX DX12 status overlay (MSVC x64)" OFF)

# A Windows version resource (VERSIONINFO) for a CDAL binary, so Explorer's Details tab, PowerShell's
# (Get-Item <file>).VersionInfo and the report tool show which version it is. Fields: src/version.rc.in.
if(WIN32)
    enable_language(RC)
endif()
function(cdal_version_resource target description product version)
    if(NOT WIN32)
        return()
    endif()
    string(REPLACE "." ";" parts "${version}")
    list(GET parts 0 RC_MAJOR)
    list(GET parts 1 RC_MINOR)
    list(GET parts 2 RC_PATCH)
    set(RC_VERSION ${version})
    set(RC_DESCRIPTION "${description}")
    set(RC_PRODUCT "${product}")
    get_target_property(type ${target} TYPE)
    if(type STREQUAL "EXECUTABLE")
        set(RC_FILETYPE VFT_APP)
    else()
        set(RC_FILETYPE VFT_DLL)
    endif()
    get_target_property(name ${target} OUTPUT_NAME)
    if(NOT name)
        set(name ${target})
    endif()
    get_target_property(suffix ${target} SUFFIX)
    if(NOT suffix)
        set(suffix ${CMAKE_SHARED_LIBRARY_SUFFIX})
        if(type STREQUAL "EXECUTABLE")
            set(suffix ${CMAKE_EXECUTABLE_SUFFIX})
        endif()
    endif()
    set(RC_FILE ${name}${suffix})
    set(rc ${CMAKE_CURRENT_BINARY_DIR}/version/${target}.rc)
    configure_file(${PROJECT_SOURCE_DIR}/src/version.rc.in ${rc} @ONLY)
    target_sources(${target} PRIVATE ${rc})
endfunction()

# Header-only core: target_link_libraries(your_plugin PRIVATE cdal::cdal)
add_library(cdal INTERFACE)
add_library(cdal::cdal ALIAS cdal)
target_include_directories(cdal INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(cdal INTERFACE cxx_std_17)

if(MSVC)
    set(CDAL_WARNINGS /W4 /permissive- /utf-8)
    option(CDAL_RELEASE_PDB "Emit PDB debug symbols for MSVC Release builds" ON)
    if(CDAL_RELEASE_PDB)
        add_compile_options(
            "$<$<AND:$<CONFIG:Release>,$<OR:$<COMPILE_LANGUAGE:C>,$<COMPILE_LANGUAGE:CXX>>>:/Zi>"
            "$<$<AND:$<CONFIG:Release>,$<OR:$<COMPILE_LANGUAGE:C>,$<COMPILE_LANGUAGE:CXX>>>:/FS>")
        if(CMAKE_GENERATOR MATCHES "Visual Studio")
            set(CDAL_PDB_ALTPATH "$(TargetName).pdb")
        else()
            set(CDAL_PDB_ALTPATH "%_PDB%")
        endif()
        add_link_options(
            "$<$<CONFIG:Release>:/DEBUG>"
            "$<$<CONFIG:Release>:/OPT:REF>"
            "$<$<CONFIG:Release>:/OPT:ICF>"
            "$<$<CONFIG:Release>:/PDBALTPATH:${CDAL_PDB_ALTPATH}>")
    endif()
else()
    set(CDAL_WARNINGS -Wall -Wextra -Wpedantic)
endif()

# Shared runtime with the C ABI from cdal.h (and hooks.h): cdal.dll / libcdal.so
if(CDAL_BUILD_RUNTIME)
    add_library(cdal_runtime SHARED src/cdal_c.cpp src/cdal_session.cpp src/cdal_watchdog.cpp src/cdal_runs.cpp)
    if(CDAL_BUILD_HOOKS)
        if(CMAKE_VERSION VERSION_LESS 3.28)
            message(FATAL_ERROR "CDAL_BUILD_HOOKS needs CMake 3.28 or newer (SafetyHook's minimum). "
                                "Upgrade CMake, or configure with -DCDAL_BUILD_HOOKS=OFF.")
        endif()
        include(CheckCXXSourceCompiles)
        set(CMAKE_REQUIRED_FLAGS "${CMAKE_CXX23_STANDARD_COMPILE_OPTION}")
        check_cxx_source_compiles("#include <expected>
            int main() { std::expected<int, int> e{1}; return *e - 1; }" CDAL_HAVE_STD_EXPECTED)
        unset(CMAKE_REQUIRED_FLAGS)
        if(NOT CDAL_HAVE_STD_EXPECTED)
            message(FATAL_ERROR "CDAL_BUILD_HOOKS needs std::expected (C++23) for SafetyHook: MSVC 2022, GCC 12+ "
                                "or Clang 19+. Use a newer compiler, or configure with -DCDAL_BUILD_HOOKS=OFF.")
        endif()
        include(FetchContent)
        set(CMAKE_POSITION_INDEPENDENT_CODE ON)
        set(SAFETYHOOK_FETCH_ZYDIS ON CACHE BOOL "" FORCE)
        FetchContent_Declare(safetyhook
            GIT_REPOSITORY https://github.com/cursey/safetyhook.git
            GIT_TAG v0.7.0
            GIT_SHALLOW ON
            # Keeps pages in ntdll, kernelbase, kernel32 and the C runtime executable while a
            # hook is written there (a hook on kernelbase!Sleep hung after Windows KB5132061).
            PATCH_COMMAND ${CMAKE_COMMAND} -DSAFETYHOOK_SOURCE=<SOURCE_DIR>
                          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/safetyhook-system-pages.cmake
            EXCLUDE_FROM_ALL)
        FetchContent_MakeAvailable(safetyhook)
        target_sources(cdal_runtime PRIVATE src/cdal_hooks.cpp src/cdal_hook_stats.cpp src/cdal_adapters.cpp)
        target_link_libraries(cdal_runtime PRIVATE safetyhook::safetyhook)
        target_compile_features(cdal_runtime PRIVATE cxx_std_23)
        target_compile_definitions(cdal_runtime PUBLIC CDAL_HAS_HOOKS=1)
    endif()
    add_library(cdal::runtime ALIAS cdal_runtime)
    target_link_libraries(cdal_runtime PUBLIC cdal)  # plugins that link cdal.dll include cdal.hpp: C++17
    target_include_directories(cdal_runtime PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>)
    target_compile_options(cdal_runtime PRIVATE ${CDAL_WARNINGS})
    set_target_properties(cdal_runtime PROPERTIES OUTPUT_NAME cdal PREFIX ""
        EXPORT_NAME runtime CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    cdal_version_resource(cdal_runtime "CDAL runtime: addresses and shared hooks for Crimson Desert mods" CDAL
        ${PROJECT_VERSION})
    if(MINGW)
        target_link_options(cdal_runtime PRIVATE -static)
    endif()
endif()

# cdal-resolve: the native resolver `cdal resolve` and `cdal patch-analyze` run when it is built. Header-only cdal
# and the standard library only, so it builds with MSVC, GCC and Clang.
if(CDAL_BUILD_TOOLS)
    add_executable(cdal-resolve tools/resolver/cdal_resolve.cpp)
    target_link_libraries(cdal-resolve PRIVATE cdal)
    target_compile_options(cdal-resolve PRIVATE ${CDAL_WARNINGS})
    if(WIN32)
        target_link_libraries(cdal-resolve PRIVATE psapi)
        cdal_version_resource(cdal-resolve "CDAL resolver: resolves every signature against a game executable" CDAL
            ${PROJECT_VERSION})
    endif()
    if(MINGW)
        target_link_options(cdal-resolve PRIVATE -static)
    endif()
endif()

if(WIN32 AND CDAL_BUILD_TOOLS)
    add_executable(cdal-dump tools/dumper/cdal_dump.cpp)
    target_link_libraries(cdal-dump PRIVATE cdal psapi)
    target_compile_options(cdal-dump PRIVATE ${CDAL_WARNINGS})

    add_library(cdal_resolver SHARED tools/resolver/resolver_asi.cpp)
    target_link_libraries(cdal_resolver PRIVATE cdal)
    target_compile_options(cdal_resolver PRIVATE ${CDAL_WARNINGS})
    set_target_properties(cdal_resolver PROPERTIES OUTPUT_NAME CDAL.Resolver PREFIX "" SUFFIX ".asi")

    add_library(cdal_collector SHARED tools/collector/collector_asi.cpp)
    target_link_libraries(cdal_collector PRIVATE cdal version)
    target_compile_options(cdal_collector PRIVATE ${CDAL_WARNINGS})
    set_target_properties(cdal_collector PROPERTIES OUTPUT_NAME CDAL.Collector PREFIX "" SUFFIX ".asi")
    cdal_version_resource(cdal-dump "CDAL dumper: copies the running game's image for CDAL" CDAL ${PROJECT_VERSION})
    cdal_version_resource(cdal_resolver "CDAL resolver: checks CDAL's addresses in the running game" CDAL
        ${PROJECT_VERSION})
    cdal_version_resource(cdal_collector "CDAL collector: records where mods change the game's code and vtables" CDAL
        ${PROJECT_VERSION})

    add_library(hello_cdal SHARED examples/hello_cdal/hello_cdal.cpp)
    target_link_libraries(hello_cdal PRIVATE cdal)
    target_compile_options(hello_cdal PRIVATE ${CDAL_WARNINGS})
    set_target_properties(hello_cdal PROPERTIES PREFIX "" SUFFIX ".asi")
    if(MINGW)
        target_link_options(hello_cdal PRIVATE -static)
        target_link_options(cdal-dump PRIVATE -static -municode)
        target_link_options(cdal_resolver PRIVATE -static)
        target_link_options(cdal_collector PRIVATE -static)
    endif()

    if(CDAL_BUILD_RUNTIME AND CDAL_BUILD_HOOKS)
        add_library(shared_hooks SHARED examples/shared_hooks/shared_hooks.cpp)
        target_link_libraries(shared_hooks PRIVATE cdal_runtime)
        target_compile_definitions(shared_hooks PRIVATE CDAL_SHARED)
        target_compile_options(shared_hooks PRIVATE ${CDAL_WARNINGS})
        set_target_properties(shared_hooks PROPERTIES PREFIX "" SUFFIX ".asi")
        if(MINGW)
            target_link_options(shared_hooks PRIVATE -static)
        endif()

        # Starts without cdal.dll (loader.hpp). MSVC only: it needs the linker's /DELAYLOAD.
        if(MSVC)
            add_library(optional_cdal SHARED examples/optional_cdal/optional_cdal.cpp)
            target_link_libraries(optional_cdal PRIVATE cdal_runtime delayimp)
            target_link_options(optional_cdal PRIVATE /DELAYLOAD:cdal.dll)
            target_compile_definitions(optional_cdal PRIVATE CDAL_SHARED)
            target_compile_options(optional_cdal PRIVATE ${CDAL_WARNINGS})
            set_target_properties(optional_cdal PROPERTIES PREFIX "" SUFFIX ".asi")
        endif()

        add_library(cdal_clashlab SHARED tools/clashlab/clashlab_asi.cpp)
        target_link_libraries(cdal_clashlab PRIVATE cdal_runtime safetyhook::safetyhook)
        target_compile_definitions(cdal_clashlab PRIVATE CDAL_SHARED)
        target_compile_features(cdal_clashlab PRIVATE cxx_std_23)
        target_compile_options(cdal_clashlab PRIVATE ${CDAL_WARNINGS})
        set_target_properties(cdal_clashlab PROPERTIES OUTPUT_NAME CDAL.ClashLab PREFIX "" SUFFIX ".asi")
        if(MINGW)
            target_link_options(cdal_clashlab PRIVATE -static)
        endif()

        add_library(cdal_probe SHARED tools/probe/probe_asi.cpp)
        target_link_libraries(cdal_probe PRIVATE cdal_runtime)
        target_compile_definitions(cdal_probe PRIVATE CDAL_SHARED)
        target_compile_options(cdal_probe PRIVATE ${CDAL_WARNINGS})
        set_target_properties(cdal_probe PROPERTIES OUTPUT_NAME CDAL.Probe PREFIX "" SUFFIX ".asi")

        add_library(cdal_crashtest SHARED tools/crashtest/crashtest_asi.cpp)
        target_link_libraries(cdal_crashtest PRIVATE cdal_runtime)
        target_compile_definitions(cdal_crashtest PRIVATE CDAL_SHARED)
        target_compile_options(cdal_crashtest PRIVATE ${CDAL_WARNINGS})
        set_target_properties(cdal_crashtest PROPERTIES OUTPUT_NAME CDAL.CrashTest PREFIX "" SUFFIX ".asi")
        if(MINGW)
            target_link_options(cdal_probe PRIVATE -static)
        endif()
    endif()
endif()

if(CDAL_BUILD_TESTS)
    enable_testing()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(CDAL_FIXTURE_DIR ${CMAKE_CURRENT_BINARY_DIR}/fixture)
    add_custom_command(
        OUTPUT ${CDAL_FIXTURE_DIR}/fixture.exe ${CDAL_FIXTURE_DIR}/expected.txt
        COMMAND ${CMAKE_COMMAND} -E env PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}/python
                ${Python3_EXECUTABLE} -m cdal_tools fixture ${CDAL_FIXTURE_DIR}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/python/cdal_tools/fixture.py
                ${CMAKE_CURRENT_SOURCE_DIR}/python/cdal_tools/binfmt.py
                ${CMAKE_CURRENT_SOURCE_DIR}/python/cdal_tools/pack.py
                ${CMAKE_CURRENT_SOURCE_DIR}/python/cdal_tools/sourcedb.py
        COMMENT "Generating synthetic test image")
    add_custom_target(cdal_fixture ALL DEPENDS ${CDAL_FIXTURE_DIR}/fixture.exe)

    add_executable(cdal_tests tests/cpp/test_core.cpp)
    target_link_libraries(cdal_tests PRIVATE cdal)
    target_compile_options(cdal_tests PRIVATE ${CDAL_WARNINGS})
    add_dependencies(cdal_tests cdal_fixture)
    add_test(NAME core COMMAND cdal_tests ${CDAL_FIXTURE_DIR})

    add_executable(cdal_game_tests tests/cpp/test_game.cpp)
    target_link_libraries(cdal_game_tests PRIVATE cdal)
    target_compile_options(cdal_game_tests PRIVATE ${CDAL_WARNINGS})
    add_dependencies(cdal_game_tests cdal_fixture)
    add_test(NAME game_types COMMAND cdal_game_tests ${CDAL_FIXTURE_DIR})

    add_executable(cdal_function_type_tests tests/cpp/test_functions.cpp)
    target_link_libraries(cdal_function_type_tests PRIVATE cdal)
    target_compile_options(cdal_function_type_tests PRIVATE ${CDAL_WARNINGS})
    add_test(NAME function_types COMMAND cdal_function_type_tests)

    if(WIN32)
        add_executable(cdal_dump_tests tests/cpp/test_dump.cpp)
        target_link_libraries(cdal_dump_tests PRIVATE cdal)
        target_compile_options(cdal_dump_tests PRIVATE ${CDAL_WARNINGS})
        add_dependencies(cdal_dump_tests cdal_fixture)
        add_test(NAME dump COMMAND cdal_dump_tests ${CDAL_FIXTURE_DIR})
        add_test(NAME dump_python COMMAND ${CMAKE_COMMAND} -E env PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}/python
            ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_dump.py ${CDAL_FIXTURE_DIR}/normalized.cddump)
        set_tests_properties(dump PROPERTIES FIXTURES_SETUP normalized_dump)
        if(CDAL_BUILD_TOOLS)
            # --verify-disk against this test's own synthetic memory, through the real cdal-dump.
            add_dependencies(cdal_dump_tests cdal-dump)
            target_compile_definitions(cdal_dump_tests PRIVATE CDAL_DUMP_EXE="$<TARGET_FILE:cdal-dump>")
        endif()
        set_tests_properties(dump_python PROPERTIES FIXTURES_REQUIRED normalized_dump)
    endif()

    if(CDAL_BUILD_TOOLS)
        # cdal-resolve against the Python resolver (cdal resolve --python-only) on the synthetic image.
        add_executable(cdal_resolve_tests tests/cpp/test_resolve.cpp)
        target_link_libraries(cdal_resolve_tests PRIVATE cdal)
        target_compile_options(cdal_resolve_tests PRIVATE ${CDAL_WARNINGS})
        add_dependencies(cdal_resolve_tests cdal_fixture cdal-resolve)
        add_test(NAME resolve COMMAND cdal_resolve_tests $<TARGET_FILE:cdal-resolve> ${CDAL_FIXTURE_DIR}
            ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR})
    endif()

    # Plugins may build as C++20 or later, where some std::filesystem APIs differ.
    add_executable(cdal_tests_cxx20 tests/cpp/test_core.cpp)
    target_link_libraries(cdal_tests_cxx20 PRIVATE cdal)
    target_compile_options(cdal_tests_cxx20 PRIVATE ${CDAL_WARNINGS})
    set_target_properties(cdal_tests_cxx20 PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    add_dependencies(cdal_tests_cxx20 cdal_fixture)
    add_test(NAME core_cxx20 COMMAND cdal_tests_cxx20 ${CDAL_FIXTURE_DIR})

    # loader.hpp: on Windows one process per cdal.dll it can meet, because a good one stays loaded.
    add_executable(cdal_loader_tests tests/cpp/test_loader.cpp)
    target_link_libraries(cdal_loader_tests PRIVATE cdal)
    target_compile_options(cdal_loader_tests PRIVATE ${CDAL_WARNINGS})
    add_test(NAME loader_version COMMAND cdal_loader_tests version)
    if(WIN32)
        # Away from the build's own cdal.dll, so that "missing" is really missing.
        set(CDAL_LOADER_DIR ${CMAKE_CURRENT_BINARY_DIR}/loader)
        set_target_properties(cdal_loader_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CDAL_LOADER_DIR}/$<0:>exe)
        function(cdal_fake_dll name)
            add_library(cdal_fake_${name} SHARED tests/cpp/fake_cdal.cpp)
            target_compile_definitions(cdal_fake_${name} PRIVATE ${ARGN})
            set_target_properties(cdal_fake_${name} PROPERTIES OUTPUT_NAME cdal PREFIX ""
                RUNTIME_OUTPUT_DIRECTORY ${CDAL_LOADER_DIR}/$<0:>${name}
                LIBRARY_OUTPUT_DIRECTORY ${CDAL_LOADER_DIR}/$<0:>${name}
                ARCHIVE_OUTPUT_DIRECTORY ${CDAL_LOADER_DIR}/$<0:>${name})
            add_dependencies(cdal_loader_tests cdal_fake_${name})
        endfunction()
        cdal_fake_dll(new FAKE_VERSION="0.9.2" FAKE_API=9)
        cdal_fake_dll(old FAKE_VERSION="0.5.0" FAKE_API=4)
        cdal_fake_dll(ancient FAKE_VERSION="0.2.0" FAKE_API=2)
        cdal_fake_dll(other FAKE_NOT_CDAL)
        foreach(case none damaged new old ancient other function loaded)
            add_test(NAME loader_${case} COMMAND cdal_loader_tests ${case} ${CDAL_LOADER_DIR})
            set_tests_properties(loader_${case} PROPERTIES TIMEOUT 60)
        endforeach()
    endif()

    if(CDAL_BUILD_RUNTIME)
        add_executable(cdal_c_tests tests/c/test_c_api.c)
        target_link_libraries(cdal_c_tests PRIVATE cdal_runtime)
        # cdal_runtime is C++: link with the C++ driver so sanitizer and C++ runtimes come along.
        set_target_properties(cdal_c_tests PROPERTIES LINKER_LANGUAGE CXX)
        add_dependencies(cdal_c_tests cdal_fixture)
        add_test(NAME c_api COMMAND cdal_c_tests ${CDAL_FIXTURE_DIR})

        add_executable(cdal_shared_tests tests/cpp/test_shared.cpp)
        target_link_libraries(cdal_shared_tests PRIVATE cdal cdal_runtime)
        add_dependencies(cdal_shared_tests cdal_fixture)
        add_test(NAME shared_header COMMAND cdal_shared_tests ${CDAL_FIXTURE_DIR})
        set(CDAL_RUNTIME_TESTS c_api shared_header)

        if(CDAL_BUILD_HOOKS)
            add_executable(cdal_hook_tests tests/cpp/test_hooks.cpp)
            target_link_libraries(cdal_hook_tests PRIVATE cdal cdal_runtime ${CMAKE_DL_LIBS})
            target_compile_options(cdal_hook_tests PRIVATE ${CDAL_WARNINGS})
            add_dependencies(cdal_hook_tests cdal_fixture)
            add_test(NAME hooks COMMAND cdal_hook_tests ${CDAL_FIXTURE_DIR})
            if(MSVC)
                # Stands in for a mod that closes the game, for the exit note test.
                add_library(cdal_exit_helper SHARED tests/cpp/exit_helper.cpp)
                add_dependencies(cdal_hook_tests cdal_exit_helper)
            endif()
            if(MSVC)
                # The whole header set on a delay-loaded cdal.dll: with the real one, and with none.
                add_executable(cdal_delayload_tests tests/cpp/test_delayload.cpp)
                target_link_libraries(cdal_delayload_tests PRIVATE cdal cdal_runtime delayimp)
                target_link_options(cdal_delayload_tests PRIVATE /DELAYLOAD:cdal.dll)
                target_compile_options(cdal_delayload_tests PRIVATE ${CDAL_WARNINGS})
                set_target_properties(cdal_delayload_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY
                    ${CDAL_LOADER_DIR}/$<0:>exe)
                add_dependencies(cdal_delayload_tests cdal_fixture)
                add_test(NAME delayload_without_cdal COMMAND cdal_delayload_tests)
                add_test(NAME delayload_with_cdal COMMAND cdal_delayload_tests $<TARGET_FILE_DIR:cdal_runtime>
                    ${CDAL_FIXTURE_DIR})
            endif()
            list(APPEND CDAL_RUNTIME_TESTS hooks)
        endif()
        if(WIN32)
            set_tests_properties(${CDAL_RUNTIME_TESTS} PROPERTIES ENVIRONMENT_MODIFICATION
                "PATH=path_list_prepend:$<TARGET_FILE_DIR:cdal_runtime>")
        endif()
    endif()

    # For ctest --parallel (docs/maintainers/MAINTAINING.md, "Tests side by side"). cdal.dll writes hooks.log into
    # the fixture's exact folder and some tests delete it, so tests that use the fixture never run together.
    foreach(test core core_cxx20 game_types dump dump_python resolve c_api shared_header delayload_with_cdal)
        if(TEST ${test})
            set_tests_properties(${test} PROPERTIES RESOURCE_LOCK cdal_fixture)
        endif()
    endforeach()
    if(TEST hooks)
        set_tests_properties(hooks PROPERTIES RUN_SERIAL TRUE)  # measures time, and uses the fixture too
    endif()
endif()

if(CDAL_BUILD_BSX AND CDAL_BUILD_RUNTIME)
    add_subdirectory(bsx)
endif()

if(CDAL_BUILD_BSX_LUA)
    add_subdirectory(bsx/lua)
endif()

if(CDAL_BUILD_BSX_OVERLAY)
    add_subdirectory(bsx/overlay)
endif()

include(GNUInstallDirs)
install(DIRECTORY include/cdal DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS cdal EXPORT CDALTargets)
if(CDAL_BUILD_RUNTIME)
    install(TARGETS cdal_runtime EXPORT CDALTargets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
install(EXPORT CDALTargets NAMESPACE cdal:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CDAL
    FILE CDALConfig.cmake)
