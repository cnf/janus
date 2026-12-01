# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.22)

# Board layer is selected by the preset's BOARD cache var (boards/<BOARD>).
if(NOT BOARD)
    message(FATAL_ERROR "BOARD not set; build through a preset (idf.py --preset <name> build)")
endif()
if(NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/boards/${BOARD})
    message(FATAL_ERROR "Unknown BOARD '${BOARD}': no boards/${BOARD}")
endif()
list(APPEND EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards/${BOARD})

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Component CMakeLists run their requirements pass in a separate script without the project's
# cache vars, so ${BOARD} is empty there. Publish it as a build property instead.
idf_build_set_property(JANUS_BOARD ${BOARD})
# project name = image project_name = the launcher's label in the boot menu
project(Janus)
