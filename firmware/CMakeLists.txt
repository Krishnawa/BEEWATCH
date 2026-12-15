# =============================================================================
#  BEEWATCH MK-2 firmware - top-level build file
# =============================================================================
#
#  What is this file?
#  ------------------
#  ESP-IDF uses a build tool called CMake. CMake looks for a file named
#  "CMakeLists.txt" in the project folder to learn what to build.
#
#  This top-level file is tiny on purpose. It only says:
#    1. which CMake version we need,
#    2. "this is an ESP-IDF project" (by pulling in ESP-IDF's own build rules),
#    3. what the project is called.
#
#  ESP-IDF then finds the rest automatically:
#    - main/         -> the application (app_main() lives here)
#    - components/   -> our own reusable building blocks (board, display, buttons)
#    - managed_components/ -> libraries downloaded from the internet
#                             (LVGL etc.), listed in main/idf_component.yml
#
#  You normally never edit this file.
# =============================================================================

cmake_minimum_required(VERSION 3.22)

# $ENV{IDF_PATH} is set when you run ". ~/esp/esp-idf-v6.1.1/export.sh"
# (see docs/01-SETUP.md). project.cmake contains all of ESP-IDF's build logic.
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# The name of the firmware. The output file will be build/beewatch.bin
project(beewatch)
