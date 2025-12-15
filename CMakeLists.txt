cmake_minimum_required(VERSION 3.20)
project(OMTOutTOP LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# === External SDKs (NOT included in this repository) ===
# Users must provide these paths manually.
set(TD_SDK_DIR "" CACHE PATH "Path to TouchDesigner C++ SDK")
set(OMT_SDK_DIR "" CACHE PATH "Path to OMT SDK")
set(OMT_LIB_DIR "" CACHE PATH "Path to OMT libraries")

if (NOT TD_SDK_DIR OR NOT OMT_SDK_DIR OR NOT OMT_LIB_DIR)
    message(FATAL_ERROR
        "Required SDK paths are not set.\n"
        "Please specify TD_SDK_DIR, OMT_SDK_DIR, and OMT_LIB_DIR."
    )
endif()

include_directories(
    ${TD_SDK_DIR}
    ${OMT_SDK_DIR}
)

add_library(OMTOutTOP SHARED
    src/OMTOutTOP.cpp
    src/FrameQueue.cpp
)

target_link_directories(OMTOutTOP PRIVATE ${OMT_LIB_DIR})
target_link_libraries(OMTOutTOP PRIVATE omt)
