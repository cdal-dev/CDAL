# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
# Run the shipped script and a small set of checks in the same sandbox.
# Only the build-tree copy receives test code. The runner gives each run
# an isolated data directory and no access to the game.
set(source "${CMAKE_CURRENT_LIST_DIR}/../cookbook/photo_studio_pose")
set(script "${CMAKE_CURRENT_BINARY_DIR}/test-data/photo-session/photo_studio_pose")
file(MAKE_DIRECTORY "${script}")
file(COPY "${source}/data/catalogs" DESTINATION "${script}/data")
file(COPY "${source}/locales" "${source}/script.json" DESTINATION "${script}")
file(GLOB modules "${source}/*.lua")
file(COPY ${modules} DESTINATION "${script}")
file(READ "${source}/settings.ini" settings)
string(REPLACE "WorldSpeed=1.0" "WorldSpeed=0.0" settings "${settings}")
file(WRITE "${script}/settings.ini" "${settings}")
file(READ "${source}/main.lua" main)
file(READ "${CMAKE_CURRENT_LIST_DIR}/photo_studio_session.lua" checks)
foreach(server IN ITEMS 0 1)
    file(WRITE "${script}/main.lua" "${main}\nlocal server = ${server} == 1\n${checks}")
    execute_process(COMMAND "${RUNNER}" "${script}" --mock-world --fast --seconds 2
        --language KOR --set "Lua/ServerCommands=${server}"
        RESULT_VARIABLE result OUTPUT_VARIABLE log ERROR_VARIABLE err)
    if(NOT result EQUAL 0 OR NOT log MATCHES "PHOTO_SESSION_OK")
        message(FATAL_ERROR "ServerCommands=${server}: ${log}\n${err}")
    endif()
endforeach()
