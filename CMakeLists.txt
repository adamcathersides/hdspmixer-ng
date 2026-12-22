# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.22)
project(hdspmixer-ng VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
add_compile_options(-Wall -Wextra)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Test)
find_package(ALSA REQUIRED)

# Mixer rules. Links neither Qt nor ALSA.
add_library(core STATIC
    src/core/gain.cpp
    src/core/layout.cpp
    src/core/mixer.cpp
    src/core/param.cpp
)
target_include_directories(core PUBLIC src)
set_target_properties(core PROPERTIES AUTOMOC OFF)

# Access to a card's mixer and meters.
add_library(card STATIC
    src/card/alsa_card.cpp
    src/card/backend.h
    src/card/gain_writer.cpp
    src/card/sim_card.cpp
)
target_link_libraries(card PUBLIC core Qt6::Core PRIVATE ALSA::ALSA)

# The background service's state and logic.
add_library(service STATIC
    src/service/engine.cpp
    src/service/store.cpp
)
target_link_libraries(service PUBLIC core card Qt6::Core)

# Shows what the real card does. Only reads.
add_executable(probe tools/probe.cpp)
target_link_libraries(probe PRIVATE card)

enable_testing()

# hdsp_add_test(<name> [libraries...]) builds tests/<name>.cpp as a QtTest
# executable and registers it with ctest.
function(hdsp_add_test name)
    add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE Qt6::Test ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

hdsp_add_test(tst_gain core)
hdsp_add_test(tst_layout core)
hdsp_add_test(tst_mixer core)
hdsp_add_test(tst_card card)
hdsp_add_test(tst_alsa_convert card)
hdsp_add_test(tst_engine service)
