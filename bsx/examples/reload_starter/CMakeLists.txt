# Build on its own from an unzipped CDAL SDK. The helper adds C++ for the host.
cmake_minimum_required(VERSION 3.21)
project(ReloadStarter LANGUAGES C)
set(CDAL_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../.." CACHE PATH "Unpacked CDAL SDK")
add_library(ReloadStarter MODULE plugin.c)
set_target_properties(ReloadStarter PROPERTIES PREFIX "")

include("${CDAL_SDK}/bsx/include/bsx/reload.cmake")
bsx_enable_reload(ReloadStarter LOGIC logic.c)

install(FILES "${CDAL_SDK}/LICENSE" "${CDAL_SDK}/THIRD_PARTY_NOTICES.md"
    DESTINATION BSX/plugins/ReloadStarter COMPONENT ReloadStarter EXCLUDE_FROM_ALL)
