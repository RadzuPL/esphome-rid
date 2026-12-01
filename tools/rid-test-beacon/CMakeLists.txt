cmake_minimum_required(VERSION 3.16)

# Reuse the opendroneid component of the sniffer.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../sniffer/components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(rid-test-beacon)
