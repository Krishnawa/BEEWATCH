# =============================================================================
#  BEEWATCH MK-2 "full" firmware - top-level build file
# =============================================================================
#  Same idea as firmware/CMakeLists.txt: this only says "this folder is an
#  ESP-IDF project". ESP-IDF then finds main/ and every folder in components/
#  by itself. You normally never edit this file.
# =============================================================================
cmake_minimum_required(VERSION 3.22)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# The output file will be build/beewatch_full.bin
project(beewatch_full)
