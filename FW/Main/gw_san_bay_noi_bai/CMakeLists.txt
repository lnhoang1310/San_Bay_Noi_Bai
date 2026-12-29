# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/component/espressif_esp_modem_1.1.0")
# Phien ban firmware: DOI O DAY moi lan phat hanh (ghi vao file .bin, OTA tu server kiem tra truong nay,
# APP_FW_VERSION trong code cung lay tu day)
set(PROJECT_VER "1.0.2")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(gw_san_bay_noi_bai)