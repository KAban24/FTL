cmake_minimum_required(VERSION 3.16)
project(FTL VERSION 0.6.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SF_SAFETY_LEVEL "AUTO" CACHE STRING "SF safety level: AUTO (Debug=HARD, Release=MEDIUM), LIGHT, MEDIUM or HARD")
set_property(CACHE SF_SAFETY_LEVEL PROPERTY STRINGS AUTO LIGHT MEDIUM HARD)

string(TOUPPER "${SF_SAFETY_LEVEL}" SF_SAFETY_LEVEL_UPPER)
if(SF_SAFETY_LEVEL_UPPER MATCHES "^SF_SAFETY_LEVEL_")
    string(REGEX REPLACE "^SF_SAFETY_LEVEL_" "" SF_SAFETY_LEVEL_UPPER "${SF_SAFETY_LEVEL_UPPER}")
endif()
if(SF_SAFETY_LEVEL_UPPER STREQUAL "HIGH")
    set(SF_SAFETY_LEVEL_UPPER "HARD")
endif()
if(NOT SF_SAFETY_LEVEL_UPPER STREQUAL "AUTO" AND
   NOT SF_SAFETY_LEVEL_UPPER STREQUAL "LIGHT" AND
   NOT SF_SAFETY_LEVEL_UPPER STREQUAL "MEDIUM" AND
   NOT SF_SAFETY_LEVEL_UPPER STREQUAL "HARD")
    message(FATAL_ERROR "SF_SAFETY_LEVEL must be AUTO, LIGHT, MEDIUM or HARD")
endif()
option(FTL_SAFETY_COMPILE "Compile-time safety profile: strict SF HARD, plus two nested sanitizer builds (ASan+UBSan memory and TSan threads) with tests" OFF)
if(FTL_SAFETY_COMPILE)
    set(SF_SAFETY_LEVEL_UPPER "HARD")
endif()

option(FTL_OPTIMIZE_FOR_SIZE "Optimize FTL targets for code size (-Os/-Oz with LTO)" OFF)
if(FTL_OPTIMIZE_FOR_SIZE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        add_compile_options(-Oz)
    else()
        add_compile_options(-Os)
    endif()
    add_compile_options(-flto)
    add_link_options(-flto)
endif()

set(FTL_SIMD_LEVEL "AVX2" CACHE STRING "Maximum SIMD ISA level: SCALAR (no explicit SIMD), SSE2 (128-bit), AVX2 (256-bit runtime-dispatched; AVX-512 only via explicit FTL_SIMD_FUN_512/ALL_512 opt-in)")
set_property(CACHE FTL_SIMD_LEVEL PROPERTY STRINGS SCALAR SSE2 AVX2)
string(TOUPPER "${FTL_SIMD_LEVEL}" FTL_SIMD_LEVEL_UPPER)
if(NOT FTL_SIMD_LEVEL_UPPER STREQUAL "SCALAR" AND
   NOT FTL_SIMD_LEVEL_UPPER STREQUAL "SSE2" AND
   NOT FTL_SIMD_LEVEL_UPPER STREQUAL "AVX2")
    message(FATAL_ERROR "FTL_SIMD_LEVEL must be SCALAR, SSE2 or AVX2")
endif()
if(FTL_SIMD_LEVEL_UPPER STREQUAL "SCALAR")
    set(FTL_SIMD_MAX_LEVEL 0)
elseif(FTL_SIMD_LEVEL_UPPER STREQUAL "SSE2")
    set(FTL_SIMD_MAX_LEVEL 1)
else()
    set(FTL_SIMD_MAX_LEVEL 2)
endif()

option(FTL_BUILD_TESTS "Build FTL and SF tests" ON)
option(FTL_BUILD_BENCHMARKS "Build FTL benchmark executables" OFF)
option(FTL_ENABLE_SANITIZERS "Enable ASan+UBSan for CMake test targets" OFF)

find_package(Threads REQUIRED)

function(ftl_apply_strict_options target_name)
    target_compile_options(${target_name} PRIVATE
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-exceptions>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-rtti>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wall>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wextra>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wpedantic>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wconversion>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wsign-conversion>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wshadow>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wcast-align>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wdouble-promotion>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wformat=2>
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Werror>
    )
    if(FTL_ENABLE_SANITIZERS AND
       CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target_name} PUBLIC -O1 -g -fno-omit-frame-pointer
            -fsanitize=address,undefined -fno-sanitize-recover=all)
        target_link_options(${target_name} PUBLIC -fsanitize=address,undefined)
    endif()
endfunction()

add_library(ftl_core STATIC
    allocator.cpp
    mt.cpp
    console.cpp
    filesystem.cpp
    mmap.cpp
    os/error.cpp
    os/system.cpp
    os/environment.cpp
    os/process.cpp
    os/dynamic_library.cpp
    os/pipe.cpp
    os/terminal.cpp
    os/virtual_memory.cpp
    nt.cpp
)
target_include_directories(ftl_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ftl_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
if(WIN32)
    target_link_libraries(ftl_core PUBLIC synchronization bcrypt)
endif()
ftl_apply_strict_options(ftl_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ftl_core PUBLIC -ffunction-sections -fdata-sections)
    if(UNIX AND NOT APPLE)
        target_link_options(ftl_core PUBLIC -Wl,--gc-sections)
    endif()
    if(NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize" AND
       NOT FTL_SAFETY_COMPILE AND NOT FTL_ENABLE_SANITIZERS)
        target_compile_options(ftl_core PUBLIC
            -fno-asynchronous-unwind-tables -fno-unwind-tables)
    endif()
endif()

add_library(ftl STATIC
    contract.cpp
    diagnostics.cpp
    clock.cpp
    scheduler.cpp
    network.cpp
)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/reactor.cpp)
    target_sources(ftl PRIVATE reactor.cpp)
endif()
target_include_directories(ftl PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ftl PUBLIC ftl_core Threads::Threads ${CMAKE_DL_LIBS})
if(WIN32)
    target_link_libraries(ftl PUBLIC ws2_32)
endif()
if(SF_SAFETY_LEVEL_UPPER STREQUAL "AUTO")
    target_compile_definitions(ftl PUBLIC
        "SF_SAFETY_LEVEL=$<$<CONFIG:Debug>:SF_SAFETY_LEVEL_HARD>$<$<NOT:$<CONFIG:Debug>>:SF_SAFETY_LEVEL_MEDIUM>")
else()
    target_compile_definitions(ftl PUBLIC
        "SF_SAFETY_LEVEL=SF_SAFETY_LEVEL_${SF_SAFETY_LEVEL_UPPER}")
endif()
ftl_apply_strict_options(ftl)
if(FTL_SIMD_MAX_LEVEL EQUAL 0)
    target_compile_definitions(ftl_core PUBLIC
        FTL_SIMD_MAX_LEVEL=0 FTL_SIMD_DISABLE_SSE2=1
        FTL_MEM_DISABLE_AVX2=1 FTL_MA_DISABLE_AVX2=1
        FTL_CRYPTO_DISABLE_AVX2=1 SF_CRYPTO_DISABLE_SIMD=1)
elseif(FTL_SIMD_MAX_LEVEL EQUAL 1)
    target_compile_definitions(ftl_core PUBLIC
        FTL_SIMD_MAX_LEVEL=1
        FTL_MEM_DISABLE_AVX2=1 FTL_MA_DISABLE_AVX2=1
        FTL_CRYPTO_DISABLE_AVX2=1)
else()
    target_compile_definitions(ftl_core PUBLIC FTL_SIMD_MAX_LEVEL=2)
endif()
if(FTL_SAFETY_COMPILE)
    target_compile_definitions(ftl_core PUBLIC FTL_SAFETY_COMPILE=1)
    target_compile_definitions(ftl PUBLIC FTL_SAFETY_COMPILE=1)
endif()

if(FTL_BUILD_TESTS)
    enable_testing()
    function(ftl_add_test name source)
        add_executable(${name} ${source})
        target_link_libraries(${name} PRIVATE ftl)
        target_compile_options(${name} PRIVATE
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-exceptions>
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-rtti>
        )
        add_test(NAME ${name} COMMAND ${name})
    endfunction()

    function(ftl_add_core_test name source)
        add_executable(${name} ${source})
        target_link_libraries(${name} PRIVATE ftl_core)
        target_compile_options(${name} PRIVATE
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-exceptions>
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-rtti>
        )
        add_test(NAME ${name} COMMAND ${name})
    endfunction()

    ftl_add_test(allocator_test Tests/AllocatorTest.cpp)
    ftl_add_test(allocator_hooks_test Tests/AllocatorHooksTest.cpp)
    ftl_add_test(mt_test Tests/MtTest.cpp)
    ftl_add_test(mt_hooks_test Tests/MtHooksTest.cpp)
    ftl_add_test(core_test Tests/CoreTest.cpp)
    ftl_add_test(ptr_test Tests/PtrTest.cpp)
    ftl_add_test(containers_test Tests/ContainersTest.cpp)
    ftl_add_test(string_test Tests/StringTest.cpp)
    ftl_add_test(scheduler_test Tests/SchedulerTest.cpp)
    ftl_add_test(network_test Tests/NetworkTest.cpp)
    ftl_add_test(socket_test Tests/SocketTest.cpp)
    ftl_add_test(integration_test Tests/IntegrationTest.cpp)
    ftl_add_test(fuzz_test Tests/FuzzTest.cpp)
    ftl_add_test(console_test Tests/ConsoleTest.cpp)
    ftl_add_test(filesystem_test Tests/FilesystemTest.cpp)
    ftl_add_test(crypto_test Tests/CryptoTest.cpp)
    ftl_add_test(crypto_advanced_test Tests/CryptoAdvancedTest.cpp)
    ftl_add_test(parallel_test Tests/ParallelTest.cpp)
    ftl_add_test(math_core_geo_test Tests/MathCoreGeoTest.cpp)
    ftl_add_test(math_test Tests/MathTest.cpp)
 ftl_add_core_test(simd_fun_test Tests/SimdFunTest.cpp)
    ftl_add_test(network_codec_test Tests/NetworkCodecTest.cpp)
    ftl_add_test(algorithms_test Tests/AlgorithmsTest.cpp)
    ftl_add_test(os_process_test Tests/OsProcessTest.cpp)
    ftl_add_test(os_system_io_test Tests/OsSystemIOTest.cpp)
    ftl_add_test(app_smoke_test Tests/AppSmokeTest.cpp)
    ftl_add_test(nt_test Tests/NtTest.cpp)
    ftl_add_test(safety_test Tests/SafetyTest.cpp)
    ftl_add_test(soft_contain_test Tests/SoftContainTest.cpp)
    ftl_add_test(no_stl_test Tests/NoStlTest.cpp)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/CryptoVectorTest.cpp)
        ftl_add_test(crypto_vector_test Tests/CryptoVectorTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/ReactorTest.cpp)
        ftl_add_test(reactor_test Tests/ReactorTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/HighloadTest.cpp)
        ftl_add_test(highload_test Tests/HighloadTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/RandomTest.cpp)
        ftl_add_core_test(random_test Tests/RandomTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/ConvertTest.cpp)
        ftl_add_core_test(convert_test Tests/ConvertTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/TimeSleepTest.cpp)
        ftl_add_core_test(time_sleep_test Tests/TimeSleepTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/LayerAdviceTest.cpp)
        ftl_add_test(layer_advice_test Tests/LayerAdviceTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/CoreContainersTest.cpp)
        ftl_add_core_test(core_containers_test Tests/CoreContainersTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/linearTest.cpp)
        ftl_add_core_test(linear_test Tests/linearTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/osdevTest.cpp)
        ftl_add_core_test(osdev_test Tests/osdevTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/CoreNetworkTest.cpp)
        ftl_add_core_test(core_network_test Tests/CoreNetworkTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/CoreCryptoTest.cpp)
        ftl_add_core_test(core_crypto_test Tests/CoreCryptoTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/ConcurrencyTest.cpp)
        ftl_add_core_test(concurrency_test Tests/ConcurrencyTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/ForensicsTest.cpp)
        ftl_add_test(forensics_test Tests/ForensicsTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/StlBridgeTest.cpp)
        ftl_add_core_test(stl_bridge_test Tests/StlBridgeTest.cpp)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/FreestandingProbe.cpp)
        add_executable(freestanding_probe Tests/FreestandingProbe.cpp)
        target_link_libraries(freestanding_probe PRIVATE ftl_core)
        ftl_apply_strict_options(freestanding_probe)
        target_compile_options(freestanding_probe PRIVATE
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-ffreestanding>
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-nostdinc++>
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-asynchronous-unwind-tables>
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-unwind-tables>)
        add_test(NAME freestanding_probe COMMAND freestanding_probe)
    endif()
    if(UNIX)
        if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tools/platform_matrix.sh)
            add_test(NAME platform_matrix_test
                     COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/Tools/platform_matrix.sh)
        endif()
        add_test(NAME no_stl_audit
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/Tests/audit_no_stl.sh)
        if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/audit_core_no_sf.sh)
            add_test(NAME core_no_sf_audit
                     COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/Tests/audit_core_no_sf.sh)
        endif()
    endif()
endif()

if(FTL_SAFETY_COMPILE)
    add_custom_target(ftl_safety_compile
        COMMAND ${CMAKE_COMMAND}
            -DFTL_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DFTL_BUILD_ROOT=${CMAKE_CURRENT_BINARY_DIR}/safety-compile
            -DCTEST_COMMAND=${CMAKE_CTEST_COMMAND}
            -DFTL_GENERATOR=${CMAKE_GENERATOR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/Tools/SafetyCompile.cmake
        DEPENDS ftl_core ftl
        USES_TERMINAL
        VERBATIM
    )
    add_custom_target(ftl_safety_compile_default ALL DEPENDS ftl_safety_compile)
endif()

option(FTL_BUILD_EXAMPLES "Build FTL example/site executables" ON)
if(FTL_BUILD_EXAMPLES)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/site/server.cpp)
        add_executable(site_server site/server.cpp)
        target_link_libraries(site_server PRIVATE ftl_core)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Examples/MiniGame.cpp)
        add_executable(mini_game Examples/MiniGame.cpp)
        target_link_libraries(mini_game PRIVATE ftl)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Examples/LocalhostDemo.cpp)
        add_executable(localhost_demo Examples/LocalhostDemo.cpp)
        target_link_libraries(localhost_demo PRIVATE ftl)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Examples/QuickStart.cpp)
        add_executable(quickstart Examples/QuickStart.cpp)
        target_link_libraries(quickstart PRIVATE ftl_core)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Examples/Calculator.cpp)
        add_executable(calculator Examples/Calculator.cpp)
        target_link_libraries(calculator PRIVATE ftl_core)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/BattleshipStl.cpp)
        add_executable(battleship_stl Tests/BattleshipStl.cpp)
        target_compile_options(battleship_stl PRIVATE
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-exceptions>
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fno-rtti>
        )
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Examples/Battleship.cpp)
        add_executable(battleship Examples/Battleship.cpp)
        target_link_libraries(battleship PRIVATE ftl_core)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Examples/OopConcurrency.cpp)
        add_executable(oop_concurrency Examples/OopConcurrency.cpp)
        target_link_libraries(oop_concurrency PRIVATE ftl_core)
    endif()
endif()

if(FTL_BUILD_BENCHMARKS)
    foreach(bench framework_bench parallel_bench math_bench algorithms_bench)
        if(bench STREQUAL "framework_bench")
            set(bench_src Tests/FrameworkBench.cpp)
        elseif(bench STREQUAL "parallel_bench")
            set(bench_src Tests/ParallelBench.cpp)
        elseif(bench STREQUAL "math_bench")
            set(bench_src Tests/MathBench.cpp)
        else()
            set(bench_src Tests/AlgorithmsBench.cpp)
        endif()
        if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${bench_src})
            add_executable(${bench} ${bench_src})
            target_link_libraries(${bench} PRIVATE ftl)
        endif()
    endforeach()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/NtBench.cpp)
        add_executable(nt_bench Tests/NtBench.cpp)
        target_link_libraries(nt_bench PRIVATE ftl)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/AllocatorBench.cpp)
        add_executable(allocator_bench Tests/AllocatorBench.cpp)
        target_link_libraries(allocator_bench PRIVATE ftl)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/ReactorBench.cpp)
        add_executable(reactor_bench Tests/ReactorBench.cpp)
        target_link_libraries(reactor_bench PRIVATE ftl)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/MtBench.cpp)
        add_executable(mt_bench Tests/MtBench.cpp)
        target_link_libraries(mt_bench PRIVATE ftl)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/CopyBench.cpp)
        add_executable(copy_bench Tests/CopyBench.cpp)
        target_link_libraries(copy_bench PRIVATE ftl_core)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/CryptoBench.cpp)
        add_executable(crypto_bench Tests/CryptoBench.cpp)
        target_link_libraries(crypto_bench PRIVATE ftl_core)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/TortureCompare.cpp)
        add_executable(torture_compare_core Tests/TortureCompare.cpp)
        target_compile_definitions(torture_compare_core PRIVATE TORTURE_VARIANT_CORE)
        target_link_libraries(torture_compare_core PRIVATE ftl_core)
        ftl_apply_strict_options(torture_compare_core)
        add_executable(torture_compare_stl Tests/TortureCompare.cpp)
        target_compile_definitions(torture_compare_stl PRIVATE TORTURE_VARIANT_STL)
        ftl_apply_strict_options(torture_compare_stl)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/Bench/BenchMain.cpp)
        set(ftl_extreme_bench_sources
            Tests/Bench/BenchMain.cpp
            Tests/Bench/BenchHft.cpp
            Tests/Bench/BenchHighload.cpp
            Tests/Bench/BenchGfx.cpp
            Tests/Bench/BenchGui.cpp
            Tests/Bench/BenchDrivers.cpp
            Tests/Bench/BenchTorture.cpp
            Tests/Bench/BenchSf.cpp)
        add_executable(extreme_bench ${ftl_extreme_bench_sources})
        target_link_libraries(extreme_bench PRIVATE ftl)
        target_compile_definitions(extreme_bench PRIVATE FTL_BENCH_SF=1)
        ftl_apply_strict_options(extreme_bench)
        add_executable(extreme_bench_core ${ftl_extreme_bench_sources})
        target_link_libraries(extreme_bench_core PRIVATE ftl_core)
        ftl_apply_strict_options(extreme_bench_core)
    endif()
endif()
