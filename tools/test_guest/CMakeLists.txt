cmake_minimum_required(VERSION 3.22)

# Test guest for Janus: a minimal app that runs from an ota slot under the shared table.
# Flash it APP-ONLY into a slot (see README in this dir) - never `idf.py flash`/`app-flash`.
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(JanusTest)
