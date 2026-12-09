cmake_minimum_required(VERSION 3.16)

# Board (Display-Modell):
#   lcd5  -> Waveshare ESP32-P4-WIFI6-Touch-LCD-5  (720x1280, Standard)
#   lcd4b -> Waveshare ESP32-P4-WIFI6-Touch-LCD-4B (720x720)
#   lcd7  -> Waveshare ESP32-P4-WIFI6-Touch-LCD-7   (720x1280, LCD-X-Familie)
#   lcd8  -> Waveshare ESP32-P4-WIFI6-Touch-LCD-8   (800x1280, LCD-X-Familie)
#   lcd10 -> Waveshare ESP32-P4-WIFI6-Touch-LCD-10.1 (800x1280, LCD-X-Familie)
# Jedes Board in einem eigenen Build-Ordner bauen:
#   idf.py build                                  (5", Ordner build, sdkconfig)
#   idf.py -B build_lcd4b -DBOARD=lcd4b build     (4B, Ordner build_lcd4b, sdkconfig.lcd4b)
#   idf.py -B build_lcd7 -DBOARD=lcd7 build       (ebenso lcd8, lcd10)
# Die Board-Paket-Abhaengigkeit steckt in boards/<board>/wd_board/idf_component.yml.
if(NOT DEFINED BOARD)
    set(BOARD lcd5)
endif()
set(BOARD "${BOARD}" CACHE STRING "Board: lcd5, lcd4b, lcd7, lcd8 oder lcd10")
# Projektname je Board (Name der .bin, Prüfung beim Update über die Webseite;
# muss zu BOARD_PROJEKT_* in main/board.h passen)
set(WD_PROJEKT_lcd5  wanddisplay)
set(WD_PROJEKT_lcd4b wanddisplay-4b)
set(WD_PROJEKT_lcd7  wanddisplay-7)
set(WD_PROJEKT_lcd8  wanddisplay-8)
set(WD_PROJEKT_lcd10 wanddisplay-10)
if(NOT DEFINED WD_PROJEKT_${BOARD})
    message(FATAL_ERROR "Unbekanntes Board '${BOARD}' (erlaubt: lcd5, lcd4b, lcd7, lcd8, lcd10)")
endif()
set(WD_PROJEKT ${WD_PROJEKT_${BOARD}})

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
    set(WD_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.lock")
else()
    list(APPEND SDKCONFIG_DEFAULTS "sdkconfig.defaults.${BOARD}")
    set(SDKCONFIG "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.${BOARD}")
    set(WD_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.${BOARD}.lock")
endif()
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/boards/${BOARD}/wd_board")

# Firmware-Version = Zeitpunkt des Builds, z. B. "2026.12.09-0815" (steht in der
# .bin, wird im "hallo" gemeldet; Symcon erkennt daran neue Firmware).
# Feste Version möglich mit: idf.py -DPROJECT_VER=1.2.3 build
if(NOT DEFINED PROJECT_VER)
    string(TIMESTAMP PROJECT_VER "%Y.%m.%d-%H%M")
endif()
message(STATUS "Wanddisplay-Firmware-Version: ${PROJECT_VER}")
# Die Version wird nur beim Konfigurieren ermittelt. Damit jeder Build eine
# frische Nummer bekommt, berührt der Build am Ende eine Stempeldatei, von der
# die Konfiguration abhängt -> der nächste Build konfiguriert neu.
set(WD_STEMPEL "${CMAKE_BINARY_DIR}/wd_version.stempel")
if(NOT EXISTS "${WD_STEMPEL}")
    file(TOUCH "${WD_STEMPEL}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${WD_STEMPEL}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(DEPENDENCIES_LOCK "${WD_LOCK}")
project(${WD_PROJEKT})

add_custom_target(wd_version_stempel ALL
    COMMAND ${CMAKE_COMMAND} -E touch "${WD_STEMPEL}"
    DEPENDS app
    COMMENT "Versionsstempel für den nächsten Build")
