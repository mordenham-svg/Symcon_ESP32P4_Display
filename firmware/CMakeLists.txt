cmake_minimum_required(VERSION 3.16)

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

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(wanddisplay)
