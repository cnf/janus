cmake_minimum_required(VERSION 3.16)

# The Janus bootloader, pinned to the OLDEST guest IDF (v5.5.2, OrcSDR): a bootloader boots apps of
# its own or a newer IDF. Same source as the launcher build (../../bootloader_components); only the
# bootloader is used from this project - the app here is an empty placeholder.
# Build:  IDF_VERSION=v5.5.2 idf.py bootloader      (see README.md)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(BOOTLOADER_EXTRA_COMPONENT_DIRS
                       "${CMAKE_CURRENT_LIST_DIR}/../../bootloader_components" APPEND)
project(JanusBootloader)
