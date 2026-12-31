cmake_minimum_required(VERSION 3.20)
project(LongPaopaoCursor LANGUAGES CXX)

include(CheckCXXCompilerFlag)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SHU_SOURCES src/main.cpp)
set(SHU_BASE_LIBS user32 gdi32 shell32 winmm dwmapi advapi32)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC does not keep the Win64 stack 32-byte aligned (GCC bug 54412), so aligned AVX moves can crash.
    # Feature-test the binutils 2.38+ assembler flag before enabling it.
    check_cxx_compiler_flag("-Wa,-muse-unaligned-vector-move" HAS_UNALIGNED_VECTOR_MOVE)
endif()

function(configure_shu_target target_name is_gui)
    target_include_directories(${target_name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(${target_name} PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0A00
        WINVER=0x0A00
        UNICODE
        _UNICODE
    )
    target_link_libraries(${target_name} PRIVATE ${SHU_BASE_LIBS})

    if(is_gui)
        target_compile_definitions(${target_name} PRIVATE SHUBEAN_DESKTOP_ONLY)
    else()
        target_link_libraries(${target_name} PRIVATE psapi)
    endif()

    if(MSVC)
        # Keep release flags out of Debug so /RTC1 does not conflict (MSVC D8016)
        if(is_gui)
            # Desktop binary uses /O1 /GR- on cold UI/Win32 code + hot #pragma optimize("t", on) in shu_renderer.h
            target_compile_options(${target_name} PRIVATE
                /utf-8
                /arch:AVX2
                /W3
                "$<$<NOT:$<CONFIG:Debug>>:/O1;/Oi;/Gy;/Gw;/GR-;/fp:fast>"
            )
            target_link_options(${target_name} PRIVATE
                /SUBSYSTEM:WINDOWS
                /ENTRY:mainCRTStartup
                "$<$<NOT:$<CONFIG:Debug>>:/OPT:REF;/OPT:ICF>"
            )
        else()
            target_compile_options(${target_name} PRIVATE
                /utf-8
                /arch:AVX2
                /W3
                "$<$<NOT:$<CONFIG:Debug>>:/O2;/Oi;/Ot;/Gy;/Gw;/fp:fast>"
            )
            target_link_options(${target_name} PRIVATE /SUBSYSTEM:CONSOLE)
        endif()
    else()
        target_compile_options(${target_name} PRIVATE
            -mavx2
            -Wall -Wextra -Wno-unused-parameter
            "$<$<NOT:$<CONFIG:Debug>>:-O3;-ffast-math;-ffunction-sections;-fdata-sections>"
        )
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            target_compile_options(${target_name} PRIVATE -finput-charset=UTF-8 -fexec-charset=UTF-8)
            if(HAS_UNALIGNED_VECTOR_MOVE)
                target_compile_options(${target_name} PRIVATE -Wa,-muse-unaligned-vector-move)
            endif()
            target_link_options(${target_name} PRIVATE -static -static-libgcc -static-libstdc++)
        elseif(MINGW)
            # LLVM-MinGW (Clang + libc++/compiler-rt): link statically without forcing libgcc/libstdc++
            target_link_options(${target_name} PRIVATE -static)
        endif()
        target_link_options(${target_name} PRIVATE $<$<NOT:$<CONFIG:Debug>>:-Wl,--gc-sections>)
        if(is_gui)
            target_link_options(${target_name} PRIVATE -mwindows)
        endif()
    endif()
endfunction()

# Desktop GUI binary (double-click to run, no console window, with embedded Shu Bean icon & version info)
add_executable(ShuBeanCursorDesktop ${SHU_SOURCES} res/shubean.rc)
configure_shu_target(ShuBeanCursorDesktop TRUE)

# CLI binary (supports --benchmark and --preview-sheet)
add_executable(ShuBeanCursor ${SHU_SOURCES})
configure_shu_target(ShuBeanCursor FALSE)
