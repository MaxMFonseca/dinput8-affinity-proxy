cmake_minimum_required(VERSION 3.20)
project(dinput8_affinity_proxy LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "This project targets Windows only.")
endif()

add_library(dinput8 SHARED src/main.cpp)

target_compile_features(dinput8 PRIVATE cxx_std_20)
target_compile_definitions(dinput8 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

if(MSVC)
    target_compile_options(dinput8 PRIVATE /W4 /permissive-)
else()
    target_compile_options(dinput8 PRIVATE -Wall -Wextra -Wpedantic)
endif()

set_target_properties(dinput8 PROPERTIES
    OUTPUT_NAME "dinput8"
    PREFIX ""
)
