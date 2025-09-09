cmake_minimum_required(VERSION 3.16)
project(serial_cross_platform C CXX)
set(CMAKE_CXX_STANDARD 17)

add_executable(serial_demo
  src/main.cpp
  src/device.cpp
  src/device.h
)

if (WIN32)
  target_compile_definitions(serial_demo PRIVATE WIN32 _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(serial_demo PRIVATE SetupAPI)
elseif(APPLE)
  target_compile_definitions(serial_demo PRIVATE OSX)
else()
  target_compile_definitions(serial_demo PRIVATE LINUX)
endif()