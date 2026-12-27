cmake_minimum_required(VERSION 3.16)
# All libraries come from fetch_components.sh at fixed versions, so the component manager is not needed.
set(ENV{IDF_COMPONENT_MANAGER} 0)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
set(COMPONENTS main)
project(stopwatch-remote)
