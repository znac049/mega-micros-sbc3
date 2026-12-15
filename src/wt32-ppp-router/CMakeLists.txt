cmake_minimum_required(VERSION 3.16)
# Components shared by the WT32-ETH01 projects (the OLED status display)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../wt32-common/components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(wt32_ppp_router)
