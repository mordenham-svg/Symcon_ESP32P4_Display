cmake_minimum_required(VERSION 3.16)

# Board (Display-Modell):
#   lcd5  -> Waveshare ESP32-P4-WIFI6-Touch-LCD-5  (720x1280, Standard)
#   lcd4b -> Waveshare ESP32-P4-WIFI6-Touch-LCD-4B (720x720)
# Jedes Board in einem eigenen Build-Ordner bauen:
#   idf.py build                                  (5", Ordner build, sdkconfig)
#   idf.py -B build_lcd4b -DBOARD=lcd4b build     (4B, Ordner build_lcd4b, sdkconfig.lcd4b)
# Die Board-Paket-Abhaengigkeit steckt in boards/<board>/wd_board/idf_component.yml.
if(NOT DEFINED BOARD)
    set(BOARD lcd5)
endif()
set(BOARD "${BOARD}" CACHE STRING "Board: lcd5 oder lcd4b")
if(NOT BOARD STREQUAL "lcd5" AND NOT BOARD STREQUAL "lcd4b")
    message(FATAL_ERROR "Unbekanntes Board '${BOARD}' (erlaubt: lcd5, lcd4b)")
endif()

# Chip-Revision des ESP32-P4 auf dem Board:
#   3   -> sdkconfig.defaults.rev3_x  (neuere Boards, Standard)
#   1   -> sdkconfig.defaults.rev1_3  (ältere Boards mit Rev. 1.x)
# Umstellen: idf.py -DP4_REV=1 fullclean build   (oder hier ändern)
if(NOT DEFINED P4_REV)
    set(P4_REV 3)
endif()
if(P4_REV EQUAL 1)
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.defaults.rev1_3")
else()
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.defaults.rev3_x")
endif()

if(BOARD STREQUAL "lcd5")
    # unverändert gegenüber früher: sdkconfig, dependencies.lock, Projektname
    # "wanddisplay" (die OTA-Prüfung der vorhandenen 5"-Geräte erwartet ihn)
    set(WD_PROJEKT wanddisplay)
    set(WD_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.lock")
else()
    list(APPEND SDKCONFIG_DEFAULTS "sdkconfig.defaults.${BOARD}")
    set(SDKCONFIG "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.${BOARD}")
    set(WD_PROJEKT wanddisplay-4b)
    set(WD_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.${BOARD}.lock")
endif()
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/boards/${BOARD}/wd_board")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(DEPENDENCIES_LOCK "${WD_LOCK}")
project(${WD_PROJEKT})
