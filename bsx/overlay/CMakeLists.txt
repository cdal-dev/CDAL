if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "BSX Overlay requires Windows x64 and MSVC.")
endif()
if(NOT CDAL_BUILD_BSX OR NOT CDAL_BUILD_RUNTIME OR NOT CDAL_BUILD_HOOKS)
    message(FATAL_ERROR "BSX Overlay requires BSX, the CDAL runtime and shared hooks.")
endif()
include(FetchContent)
# ImGui 1.91.9b-docking and ReShade 6.5.1 agree on ImGui function table 19191.
FetchContent_Declare(bsx_imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG 52fe0a05a7b1aa180a202bb24f0f2a049a9c1b7d)
# Headers only. Do not configure/build ReShade itself or ship its binaries.
FetchContent_Declare(bsx_reshade
    GIT_REPOSITORY https://github.com/crosire/reshade.git
    GIT_TAG f1332dfe8fb1c61a726d53af069cc2a2fcacae7f
    SOURCE_SUBDIR bsx-unused)
FetchContent_MakeAvailable(bsx_imgui bsx_reshade)
# FidelityFX API headers only. This pin checks the observed 144-byte layout;
# it does NOT establish the version of the game's loaded provider.
set(bsx_ffx_commit c6efa6bf7f2027b3ec94f28578bb5965eabb9e55) # SDK v1.1.4
set(bsx_ffx_headers ${CMAKE_BINARY_DIR}/_deps/bsx_ffx_headers)
file(MAKE_DIRECTORY ${bsx_ffx_headers})
function(bsx_ffx_header name path hash)
    file(DOWNLOAD https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/${bsx_ffx_commit}/${path}
        ${bsx_ffx_headers}/${name} EXPECTED_HASH SHA256=${hash} TLS_VERIFY ON TIMEOUT 30)
endfunction()
bsx_ffx_header(ffx_api.h ffx-api/include/ffx_api/ffx_api.h 408b4203545e8299ed188fbb1d9ddfe0932b73ea6e8b14fe10edcf1f45771561)
bsx_ffx_header(ffx_api_types.h ffx-api/include/ffx_api/ffx_api_types.h dee2782813d22047c068e0fb27d1347324f8ce79d280a4672848b3b294cb12fe)
bsx_ffx_header(ffx_framegeneration.h ffx-api/include/ffx_api/ffx_framegeneration.h 344936dccf49267d4421d1d74dc6db617d0a83c5a9f5991841325e812a38f127)
bsx_ffx_header(LICENSE.txt LICENSE.txt 82cf74fc23885107c7f69249ac3f1dac55898ff68320eb2c753984cae6b2d78a)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             layouts/camera_studio.json layouts/world.json layouts/wardrobe.json)
file(READ "layouts/camera_studio.json" BSX_CAMERA_STUDIO)
file(READ "layouts/world.json" BSX_WORLD_CONTROLS)
file(READ "layouts/wardrobe.json" BSX_WARDROBE)
configure_file(layouts/camera_studio.hpp.in camera_studio.hpp @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS layouts/palettes.json)
file(READ "layouts/palettes.json" BSX_DESIGNER_PALETTES)
configure_file(layouts/palettes.hpp.in palettes.hpp @ONLY)
add_library(bsx_overlay_model STATIC model.cpp native_ui.cpp custom_ui_schema.cpp ui_skin.cpp locale.cpp ui.cpp)
target_include_directories(bsx_overlay_model PUBLIC . ../include ../lua PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(bsx_overlay_model PUBLIC cxx_std_17)
target_compile_definitions(bsx_overlay_model PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(bsx_overlay_model PRIVATE ${CDAL_WARNINGS} /EHa)
add_library(bsx_overlay_imgui STATIC
    ${bsx_imgui_SOURCE_DIR}/imgui.cpp ${bsx_imgui_SOURCE_DIR}/imgui_draw.cpp
    ${bsx_imgui_SOURCE_DIR}/imgui_tables.cpp ${bsx_imgui_SOURCE_DIR}/imgui_widgets.cpp
    imgui_dx12.cpp
    ${bsx_imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    ${bsx_imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp)
target_include_directories(bsx_overlay_imgui PUBLIC ${bsx_imgui_SOURCE_DIR} ${bsx_imgui_SOURCE_DIR}/backends)
target_compile_definitions(bsx_overlay_imgui PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_features(bsx_overlay_imgui PRIVATE cxx_std_17)
target_link_libraries(bsx_overlay_imgui PRIVATE d3d12 dxgi d3dcompiler dwmapi)
add_library(bsx_overlay_input STATIC input.cpp)
target_link_libraries(bsx_overlay_input PUBLIC bsx_overlay_imgui)
target_compile_features(bsx_overlay_input PUBLIC cxx_std_17)
target_compile_definitions(bsx_overlay_input PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(bsx_overlay_input PRIVATE ${CDAL_WARNINGS} /EHa)
add_library(bsx_overlay_custom_ui STATIC custom_ui_renderer.cpp)
target_link_libraries(bsx_overlay_custom_ui PUBLIC bsx_overlay_model bsx_overlay_imgui PRIVATE ole32)
target_compile_features(bsx_overlay_custom_ui PUBLIC cxx_std_17)
target_compile_definitions(bsx_overlay_custom_ui PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(bsx_overlay_custom_ui PRIVATE ${CDAL_WARNINGS} /EHa)
add_library(bsx_overlay MODULE plugin.cpp startup.cpp renderer.cpp detached_renderer.cpp reshade.cpp frame_generation.cpp)
target_include_directories(bsx_overlay PRIVATE ${bsx_reshade_SOURCE_DIR}/include ${bsx_ffx_headers})
target_link_libraries(bsx_overlay PRIVATE bsx_overlay_model bsx_overlay_custom_ui bsx_overlay_input cdal_runtime d3d12 d3dcompiler dxgi dwmapi comctl32 shell32 ole32)
target_compile_definitions(bsx_overlay PRIVATE CDAL_SHARED)
target_compile_options(bsx_overlay PRIVATE ${CDAL_WARNINGS})
target_compile_options(bsx_overlay PRIVATE /EHa)
set_target_properties(bsx_overlay PROPERTIES OUTPUT_NAME BSX.Overlay PREFIX "")
add_custom_command(TARGET bsx_overlay POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:bsx_overlay>/licenses
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${bsx_imgui_SOURCE_DIR}/LICENSE.txt
        $<TARGET_FILE_DIR:bsx_overlay>/licenses/imgui-LICENSE.txt
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${bsx_reshade_SOURCE_DIR}/LICENSE.md
        $<TARGET_FILE_DIR:bsx_overlay>/licenses/reshade-LICENSE.md
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${bsx_ffx_headers}/LICENSE.txt
        $<TARGET_FILE_DIR:bsx_overlay>/licenses/fidelityfx-LICENSE.txt
    VERBATIM)
# Headless offscreen D3D11 + Dear ImGui + UiSkin + CustomUiRenderer snapshot tool.
add_executable(bsx_overlay_snap tools/overlay_snap.cpp)
target_link_libraries(bsx_overlay_snap PRIVATE bsx_overlay_model bsx_overlay_custom_ui bsx_overlay_imgui d3d11 dxgi shell32 ole32)
target_compile_features(bsx_overlay_snap PRIVATE cxx_std_17)
target_compile_definitions(bsx_overlay_snap PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(bsx_overlay_snap PRIVATE ${CDAL_WARNINGS})
set_target_properties(bsx_overlay_snap PROPERTIES OUTPUT_NAME bsx-overlay-snap)
add_custom_command(TARGET bsx_overlay_snap POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${bsx_imgui_SOURCE_DIR}/LICENSE.txt
        $<TARGET_FILE_DIR:bsx_overlay_snap>/bsx-overlay-snap-LICENSE.txt
    VERBATIM)
if(CDAL_BUILD_TESTS)
    add_executable(bsx_overlay_renderer_tests renderer_tests.cpp)
    target_link_libraries(bsx_overlay_renderer_tests PRIVATE bsx_overlay_model bsx_overlay_custom_ui bsx_overlay_input cdal_runtime d3d12 d3dcompiler dxgi comctl32 shell32 ole32)
    target_compile_definitions(bsx_overlay_renderer_tests PRIVATE CDAL_SHARED)
    target_compile_options(bsx_overlay_renderer_tests PRIVATE ${CDAL_WARNINGS} /EHa)
    add_test(NAME bsx_overlay_renderer COMMAND bsx_overlay_renderer_tests)
    set_tests_properties(bsx_overlay_renderer PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:cdal_runtime>")
    if(TARGET bsx_lua_tests)
        # Exercise the real skin service over the Lua test pipe, including Debug
        # where LuaJIT and the overlay model use different MSVC runtimes.
        target_sources(bsx_lua_tests PRIVATE ui_skin.cpp custom_ui_schema.cpp)
        target_include_directories(bsx_lua_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        target_compile_definitions(bsx_lua_tests PRIVATE BSX_TEST_OVERLAY_SKINS)
    endif()
    add_executable(bsx_overlay_tests tests.cpp)
    target_link_libraries(bsx_overlay_tests PRIVATE bsx_overlay_model)
    target_compile_options(bsx_overlay_tests PRIVATE ${CDAL_WARNINGS})
    add_test(NAME bsx_overlay_model COMMAND bsx_overlay_tests ${CMAKE_CURRENT_BINARY_DIR}/test-data)
    add_executable(bsx_overlay_discovery_tests discovery_tests.cpp)
    target_link_libraries(bsx_overlay_discovery_tests PRIVATE bsx_overlay_model)
    target_compile_options(bsx_overlay_discovery_tests PRIVATE ${CDAL_WARNINGS})
    add_test(NAME bsx_overlay_discovery COMMAND bsx_overlay_discovery_tests)
    add_executable(bsx_overlay_interaction_tests interaction_tests.cpp)
    target_link_libraries(bsx_overlay_interaction_tests PRIVATE bsx_overlay_model bsx_overlay_input shell32 ole32)
    target_compile_options(bsx_overlay_interaction_tests PRIVATE ${CDAL_WARNINGS})
    add_test(NAME bsx_overlay_interaction COMMAND bsx_overlay_interaction_tests)
    add_executable(bsx_overlay_framegen_tests frame_generation_tests.cpp)
    target_include_directories(bsx_overlay_framegen_tests PRIVATE ${bsx_ffx_headers})
    target_link_libraries(bsx_overlay_framegen_tests PRIVATE bsx_overlay_model cdal)
    target_compile_options(bsx_overlay_framegen_tests PRIVATE ${CDAL_WARNINGS})
    add_test(NAME bsx_overlay_framegen COMMAND bsx_overlay_framegen_tests)
    add_executable(bsx_overlay_detached_tests detached_tests.cpp detached_renderer.cpp)
    target_include_directories(bsx_overlay_detached_tests PRIVATE ../../include)
    target_link_libraries(bsx_overlay_detached_tests PRIVATE bsx_overlay_model bsx_overlay_custom_ui bsx_overlay_input dwmapi shell32 ole32)
    target_compile_options(bsx_overlay_detached_tests PRIVATE ${CDAL_WARNINGS} /EHa)
    add_test(NAME bsx_overlay_detached COMMAND bsx_overlay_detached_tests)
    # 77: session 0 has no swap chains, so a CI runner that is a service runs only its first half.
    set_tests_properties(bsx_overlay_detached PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)
    add_executable(bsx_overlay_custom_ui_tests custom_ui_tests.cpp)
    target_link_libraries(bsx_overlay_custom_ui_tests PRIVATE bsx_overlay_custom_ui ole32)
    target_compile_options(bsx_overlay_custom_ui_tests PRIVATE ${CDAL_WARNINGS})
    add_test(NAME bsx_overlay_custom_ui COMMAND bsx_overlay_custom_ui_tests)
    set_tests_properties(bsx_overlay_custom_ui PROPERTIES TIMEOUT 30)
    add_executable(bsx_overlay_startup_tests startup_tests.cpp plugin.cpp startup.cpp)
    target_include_directories(bsx_overlay_startup_tests PRIVATE ../../include)
    target_link_libraries(bsx_overlay_startup_tests PRIVATE bsx_overlay_model)
    target_compile_options(bsx_overlay_startup_tests PRIVATE ${CDAL_WARNINGS} /EHa)
    target_compile_definitions(bsx_overlay_startup_tests PRIVATE CDAL_BUILDING_DLL BSX_OVERLAY_DISCOVERY_TIMEOUT_MS=1000)
    foreach(case success approval reshade failure timeout no_frame no_dxgi no_keys disabled_missing_api disabled_default disabled_zero disabled_invalid disabled_negative detached_auto detached_explicit detached_explicit_fail detached_timeout explicit_dx12 explicit_reshade explicit_reshade_missing)
        add_test(NAME bsx_overlay_startup_${case} COMMAND bsx_overlay_startup_tests ${case})
        set_tests_properties(bsx_overlay_startup_${case} PROPERTIES TIMEOUT 10)
    endforeach()
    add_test(NAME bsx_overlay_snap_smoke COMMAND bsx_overlay_snap --self-test "${CMAKE_CURRENT_BINARY_DIR}/test-data/overlay_snap_smoke")
    set_tests_properties(bsx_overlay_snap_smoke PROPERTIES TIMEOUT 30 PASS_REGULAR_EXPRESSION "BSX_OVERLAY_SNAP_SELF_TEST_OK")
    # These open windows, use the graphics card and wait for deadlines, so each runs alone
    # (docs/maintainers/MAINTAINING.md, "Tests side by side").
    get_property(bsx_overlay_all_tests DIRECTORY PROPERTY TESTS)
    set_tests_properties(${bsx_overlay_all_tests} PROPERTIES RUN_SERIAL TRUE)
endif()
