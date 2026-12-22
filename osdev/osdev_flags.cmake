# Ready-to-use CMake compilation flags for building a freestanding OS kernel
# using FTL OSDev (osdev/osdev.hpp).
#
# Usage in your kernel CMakeLists.txt:
#   include("${FTL_DIR}/osdev/osdev_flags.cmake")
#   ftl_osdev_configure_target(my_kernel ARCH x86_64)

function(ftl_osdev_configure_target target)
    cmake_parse_arguments(ARG "" "ARCH" "" ${ARGN})
    if(NOT ARG_ARCH)
        set(ARG_ARCH "x86_64")
    endif()

    target_compile_definitions(${target} PRIVATE
        FTL_OSDEV=1
        FTL_FREESTANDING=1
        FTL_KERNEL_MODE=1
        FTL_NO_TLS=1
        FTL_NO_CRT=1
        FTL_NO_EXCEPTIONS=1
        FTL_NO_RTTI=1
        FTL_OSDEV_ALLOW_PRIVILEGED_OPS=1
    )

    target_compile_options(${target} PRIVATE
        -std=c++20
        -ffreestanding
        -fno-exceptions
        -fno-rtti
        -fno-stack-protector
        -fno-pie
        -fno-pic
        -fno-use-cxa-atexit
        -fno-threadsafe-statics
        -nostdlib
        -Wall
        -Wextra
        -Wpedantic
        -Werror
    )

    if(ARG_ARCH STREQUAL "x86_64")
        target_compile_options(${target} PRIVATE
            -m64
            -mno-red-zone
            -mno-mmx
            -mno-sse
            -mno-sse2
            -mcmodel=kernel
        )
    elseif(ARG_ARCH STREQUAL "aarch64")
        target_compile_options(${target} PRIVATE
            -mgeneral-regs-only
            -mstrict-align
        )
    elseif(ARG_ARCH STREQUAL "riscv64")
        target_compile_options(${target} PRIVATE
            -mcmodel=medany
            -mno-relax
        )
    endif()

    target_link_options(${target} PRIVATE
        -nostdlib
        -static
        -no-pie
        -Wl,--gc-sections
        -Wl,-z,max-page-size=0x1000
    )
endfunction()
