cmake_minimum_required(VERSION 3.16)

project(SimuladoP2 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0>=1.16)

set(SOLUCOES
    q1_rx_audio_teclado
    q2_av_tx
    q2_av_rx
    q3_rx_video_osd
    q4_tx_video_teclado
    q5_rx_audio_grava)

foreach(s IN LISTS SOLUCOES)
    add_executable(${s} solucoes/${s}.c)
    target_link_libraries(${s} PRIVATE PkgConfig::GST)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${s} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()
endforeach()
