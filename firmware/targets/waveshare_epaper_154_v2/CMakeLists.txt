cmake_minimum_required(VERSION 3.16)

option(QUOTAFRAME_HUB_4MB "Build the Waveshare Hub 4 MB flash layout" OFF)
if(QUOTAFRAME_HUB_4MB)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.hub.defaults")
endif()

set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../components/usage_json"
    "${CMAKE_CURRENT_LIST_DIR}/../../components/usage_core"
    "${CMAKE_CURRENT_LIST_DIR}/../../components/usage_protocol"
    "${CMAKE_CURRENT_LIST_DIR}/../../components/usage_ble"
    "${CMAKE_CURRENT_LIST_DIR}/../../components/usage_ota"
    "${CMAKE_CURRENT_LIST_DIR}/../../components/usage_rtc"
    "${CMAKE_CURRENT_LIST_DIR}/../../components/esp_desktop_buddy_folder_push")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ws_epaper_154_v2)
