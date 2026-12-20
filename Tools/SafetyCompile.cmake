if(NOT DEFINED FTL_SOURCE_DIR OR NOT DEFINED FTL_BUILD_ROOT)
    message(FATAL_ERROR "SafetyCompile.cmake requires FTL_SOURCE_DIR and FTL_BUILD_ROOT")
endif()
if(NOT DEFINED CTEST_COMMAND OR CTEST_COMMAND STREQUAL "")
    set(CTEST_COMMAND ctest)
endif()

include(ProcessorCount)
ProcessorCount(FTL_JOBS)
if(FTL_JOBS LESS 1)
    set(FTL_JOBS 1)
endif()

set(FTL_COMMON_ARGS
    -S "${FTL_SOURCE_DIR}"
    -DCMAKE_BUILD_TYPE=Debug
    -DSF_SAFETY_LEVEL=HARD
    -DFTL_SAFETY_COMPILE=OFF
    -DFTL_BUILD_TESTS=ON
    -DFTL_BUILD_EXAMPLES=OFF
    -DFTL_BUILD_BENCHMARKS=OFF
)
if(DEFINED FTL_GENERATOR AND NOT FTL_GENERATOR STREQUAL "")
    list(APPEND FTL_COMMON_ARGS -G "${FTL_GENERATOR}")
endif()

function(ftl_run_safety_pass pass_name extra_cxx_flags extra_link_flags env_asan env_ubsan env_tsan)
    set(pass_dir "${FTL_BUILD_ROOT}/${pass_name}")
    message(STATUS "[FTL_SAFETY_COMPILE] configuring ${pass_name} pass -> ${pass_dir}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" ${FTL_COMMON_ARGS} -B "${pass_dir}"
            "-DCMAKE_CXX_FLAGS=${extra_cxx_flags}"
            "-DCMAKE_EXE_LINKER_FLAGS=${extra_link_flags}"
        RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "[FTL_SAFETY_COMPILE] configure failed for ${pass_name}")
    endif()
    message(STATUS "[FTL_SAFETY_COMPILE] building ${pass_name} pass")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${pass_dir}" --parallel "${FTL_JOBS}"
        RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "[FTL_SAFETY_COMPILE] build failed for ${pass_name}")
    endif()
    message(STATUS "[FTL_SAFETY_COMPILE] testing ${pass_name} pass")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "ASAN_OPTIONS=${env_asan}"
            "UBSAN_OPTIONS=${env_ubsan}"
            "TSAN_OPTIONS=${env_tsan}"
            "${CTEST_COMMAND}" --test-dir "${pass_dir}" --output-on-failure -j "${FTL_JOBS}"
        RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "[FTL_SAFETY_COMPILE] tests failed for ${pass_name}")
    endif()
    message(STATUS "[FTL_SAFETY_COMPILE] ${pass_name} pass clean")
endfunction()

ftl_run_safety_pass(
    memory
    "-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all"
    "-fsanitize=address,undefined"
    "detect_leaks=1:abort_on_error=1"
    "halt_on_error=1:print_stacktrace=1"
    ""
)
ftl_run_safety_pass(
    threads
    "-O1 -g -fno-omit-frame-pointer -fsanitize=thread"
    "-fsanitize=thread"
    ""
    ""
    "halt_on_error=1:second_deadlock_stack=1"
)
message(STATUS "[FTL_SAFETY_COMPILE] memory + thread sanitizer passes passed")
