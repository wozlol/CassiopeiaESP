cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ../../components)
set(SDKCONFIG_DEFAULTS "../sdkconfig.common")
list(APPEND SDKCONFIG_DEFAULTS "sdkconfig.tunnel")
# One version number for everything, from version.txt at the top of the project. It goes up on every build that ships.
file(STRINGS ${CMAKE_CURRENT_LIST_DIR}/../../version.txt PROJECT_VER LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/../../version.txt)   # a new number is picked up by the next build
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(mode1)
