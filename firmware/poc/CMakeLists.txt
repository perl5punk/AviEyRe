cmake_minimum_required(VERSION 4.0)
project(AviEyRe)

set(CMAKE_CXX_STANDARD 14)
set(${CMAKE_PROJECT_NAME}_BOARD esp32s3)
set(${CMAKE_PROJECT_NAME}_PORT /dev/ttyUSB4)  # Adjust for your port

include_directories(../..)

add_executable(AviEyRe
        include/camera_pins.h
        src/main.cpp
        include/sd_helpers.h)
