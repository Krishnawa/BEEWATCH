# =============================================================================
#  BEEWATCH MK-2 "full" firmware - top-level build file
# =============================================================================
#  Same idea as firmware/CMakeLists.txt: this only says "this folder is an
#  ESP-IDF project". ESP-IDF then finds main/ and every folder in components/
#  by itself. You normally never edit this file.
# =============================================================================
cmake_minimum_required(VERSION 3.22)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# The output file will be build/beewatch_turbo.bin
project(beewatch_turbo)

# TURBO: the whole app is built for speed (-O2, sdkconfig.defaults); this
# repeats it for LVGL in case a component sets its own level.
idf_build_get_property(build_components BUILD_COMPONENTS)
foreach(c IN ITEMS lvgl__lvgl lvgl)
    if(c IN_LIST build_components)
        idf_component_get_property(lvgl_lib ${c} COMPONENT_LIB)
        target_compile_options(${lvgl_lib} PRIVATE -O2)
    endif()
endforeach()
