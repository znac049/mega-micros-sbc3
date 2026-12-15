cmake_minimum_required(VERSION 3.16)
# Components shared by the WT32-ETH01 projects (the OLED status display).
# APPEND, not set(): PlatformIO passes its src/ folder in EXTRA_COMPONENT_DIRS,
# and replacing it loses the main component ("Couldn't find the main target").
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../wt32-common/components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(wt32_ppp_router)
