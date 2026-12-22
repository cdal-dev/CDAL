# Windows DLL lifetimes are part of these tests. Never run against installed mods.
add_executable(bsx_combat_report_tests test_combat_report.cpp ../../overlay/native_ui.cpp)
target_link_libraries(bsx_combat_report_tests PRIVATE bsx_loader)
target_compile_options(bsx_combat_report_tests PRIVATE ${CDAL_WARNINGS})
add_dependencies(bsx_combat_report_tests CombatReport)
add_test(NAME bsx_combat_report COMMAND "${Python3_EXECUTABLE}" -I -B
    "${CMAKE_CURRENT_SOURCE_DIR}/run_isolated.py" 60 $<TARGET_FILE:bsx_combat_report_tests>
    $<TARGET_FILE:CombatReport> $<TARGET_FILE:CombatReport_logic> $<TARGET_FILE:CombatReport_alternate>)
set_tests_properties(bsx_combat_report PROPERTIES TIMEOUT 75 ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:cdal_runtime>")

add_executable(bsx_world_live_tests test_world_live.cpp ../../overlay/native_ui.cpp)
target_link_libraries(bsx_world_live_tests PRIVATE bsx_loader)
target_compile_options(bsx_world_live_tests PRIVATE ${CDAL_WARNINGS})
add_dependencies(bsx_world_live_tests WorldHudReload)
add_test(NAME bsx_world_hud_live COMMAND "${Python3_EXECUTABLE}" -I -B
    "${CMAKE_CURRENT_SOURCE_DIR}/run_isolated.py" 45 $<TARGET_FILE:bsx_world_live_tests>
    $<TARGET_FILE:WorldHudReload> $<TARGET_FILE:WorldHudReload_logic> $<TARGET_FILE:WorldHudReload_alternate>)
set_tests_properties(bsx_world_hud_live PROPERTIES TIMEOUT 60 ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:cdal_runtime>")

add_executable(bsx_reload_tests test_reload.cpp ../../include/bsx/reload/host.cpp)
target_link_libraries(bsx_reload_tests PRIVATE bsx_headers)
target_compile_features(bsx_reload_tests PRIVATE cxx_std_17)
target_compile_options(bsx_reload_tests PRIVATE ${CDAL_WARNINGS})
target_compile_definitions(bsx_reload_tests PRIVATE BSX_RELOAD_OWNER="Probe" BSX_RELOAD_WATCH=1)
foreach(case IN ITEMS valid declined revision crash)
    add_library(reload_${case} MODULE logic.c)
    target_link_libraries(reload_${case} PRIVATE bsx_headers)
    target_compile_definitions(reload_${case} PRIVATE BSX_RELOAD_OWNER="Probe" TEST_${case}=1)
    target_compile_options(reload_${case} PRIVATE ${CDAL_WARNINGS})
    set_target_properties(reload_${case} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    add_dependencies(bsx_reload_tests reload_${case})
endforeach()
add_dependencies(bsx_reload_tests CombatReport)
add_test(NAME bsx_reload COMMAND "${Python3_EXECUTABLE}" -I -B
    "${CMAKE_CURRENT_SOURCE_DIR}/run_isolated.py" 30 $<TARGET_FILE:bsx_reload_tests>
    $<TARGET_FILE:reload_valid>
    $<TARGET_FILE:reload_declined> $<TARGET_FILE:reload_revision> $<TARGET_FILE:CombatReport>
    $<TARGET_FILE:CombatReport_logic> $<TARGET_FILE:reload_crash>)
set_tests_properties(bsx_reload PROPERTIES TIMEOUT 45)

add_executable(bsx_live_tests test_live.cpp ../../include/bsx/reload/host.cpp ../../include/bsx/reload/live.cpp)
target_link_libraries(bsx_live_tests PRIVATE bsx_headers)
target_compile_features(bsx_live_tests PRIVATE cxx_std_17)
target_compile_options(bsx_live_tests PRIVATE ${CDAL_WARNINGS})
target_compile_definitions(bsx_live_tests PRIVATE BSX_RELOAD_OWNER="Live")
foreach(case IN ITEMS good bad)
    add_library(live_${case} MODULE live_logic.c)
    target_link_libraries(live_${case} PRIVATE bsx_headers)
    target_compile_definitions(live_${case} PRIVATE BSX_RELOAD_OWNER="Live")
    target_compile_options(live_${case} PRIVATE ${CDAL_WARNINGS})
    set_target_properties(live_${case} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    add_dependencies(bsx_live_tests live_${case})
endforeach()
target_compile_definitions(live_bad PRIVATE BAD_TRIAL=1)
add_test(NAME bsx_reload_live COMMAND "${Python3_EXECUTABLE}" -I -B
    "${CMAKE_CURRENT_SOURCE_DIR}/run_isolated.py" 30 $<TARGET_FILE:bsx_live_tests>
    $<TARGET_FILE:live_good> $<TARGET_FILE:live_bad>)
set_tests_properties(bsx_reload_live PROPERTIES TIMEOUT 45)

add_executable(bsx_reload_starter_tests test_starter.cpp)
target_link_libraries(bsx_reload_starter_tests PRIVATE bsx_loader)
target_compile_options(bsx_reload_starter_tests PRIVATE ${CDAL_WARNINGS})
add_test(NAME bsx_reload_sdk COMMAND "${Python3_EXECUTABLE}" -I -B
    "${CMAKE_CURRENT_SOURCE_DIR}/test_sdk.py" "${CMAKE_COMMAND}" "${CMAKE_GENERATOR}"
    "${CMAKE_GENERATOR_PLATFORM}" "$<CONFIG>" "$<TARGET_FILE:bsx_reload_starter_tests>"
    "$<TARGET_FILE:bsx_combat_report_tests>" "$<TARGET_FILE:bsx_world_live_tests>")
set_tests_properties(bsx_reload_sdk PROPERTIES TIMEOUT 180 WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:cdal_runtime>")
# It builds small projects for over half a minute, the longest test: start it first under ctest --parallel.
set_tests_properties(bsx_reload_sdk PROPERTIES COST 100 PROCESSORS 2)
