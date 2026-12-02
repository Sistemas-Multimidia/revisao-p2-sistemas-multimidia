cmake_minimum_required(VERSION 3.16)

project(RevisaoP2SistemasMultimidia
        VERSION 1.0
        DESCRIPTION "CMP1103 - exemplos de GStreamer para revisao da P2"
        LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Tipo de build" FORCE)
endif()

option(BUILD_GUI "Compilar o exemplo com interface GTK4 (11_gtk4_receptor)" ON)

# GStreamer 1.0 via pkg-config (traz glib/gobject junto)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0>=1.16)
message(STATUS "GStreamer encontrado: ${GST_VERSION}")

# Um executável por arquivo .c da pasta src/ (exceto o da GUI)
set(EXEMPLOS
    01_parse_launch
    02_pipeline_manual
    03_pads_dinamicos
    04_audio_rtp_tx
    05_audio_rtp_rx
    06_video_rtp_tx
    07_video_rtp_rx
    08_video_mpegts_tx
    09_video_mpegts_rx
    10_tee_gravacao)

foreach(ex IN LISTS EXEMPLOS)
    add_executable(${ex} src/${ex}.c)
    target_link_libraries(${ex} PRIVATE PkgConfig::GST)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${ex} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()
endforeach()

if(BUILD_GUI)
    pkg_check_modules(GTK4 IMPORTED_TARGET gtk4)
    if(GTK4_FOUND)
        add_executable(11_gtk4_receptor src/11_gtk4_receptor.c)
        target_link_libraries(11_gtk4_receptor PRIVATE PkgConfig::GST PkgConfig::GTK4)
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(11_gtk4_receptor PRIVATE -Wall -Wextra -Wno-unused-parameter)
        endif()
    else()
        message(WARNING "GTK4 não encontrado: 11_gtk4_receptor não será compilado (instale gtk4-devel).")
    endif()
endif()
