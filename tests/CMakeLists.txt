# Library preloaded into tests that exercise the hooks.
set(FEX_TEST_PRELOAD "${CMAKE_BINARY_DIR}/src/libfex.so")

# In AddressSanitizer builds libfex.so depends on the ASan runtime, which must be
# the first library loaded. LD_PRELOAD would otherwise load libfex.so ahead of
# it and ASan aborts, so preload the runtime first.
string(TOUPPER "${CMAKE_BUILD_TYPE}" FEX_BUILD_TYPE_UPPER)
if("${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${FEX_BUILD_TYPE_UPPER}}" MATCHES "-fsanitize=[^ ]*address")
    execute_process(
        COMMAND ${CMAKE_C_COMPILER} -print-file-name=libasan.so
        OUTPUT_VARIABLE FEX_ASAN_RUNTIME
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(EXISTS "${FEX_ASAN_RUNTIME}")
        set(FEX_TEST_PRELOAD "${FEX_ASAN_RUNTIME}:${FEX_TEST_PRELOAD}")
        message(STATUS "ASan build: preloading ${FEX_ASAN_RUNTIME} in tests")
    else()
        message(WARNING "ASan build but libasan.so not found; preload tests may fail")
    endif()
endif()

# Test that the library can be loaded
add_executable(test_loading test_loading.c)
target_link_libraries(test_loading dl)
add_test(NAME test_loading COMMAND test_loading)

# Smoke test for openat() support on a .fex file
add_executable(test_openat test_openat.c)
target_link_libraries(test_openat dl)
add_test(NAME test_openat COMMAND test_openat)
set_tests_properties(test_openat PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${FEX_TEST_PRELOAD}"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# ASCII/file read smoke test that exercises fopen/fread against a .fex file
add_executable(test_ascii_reader test_ascii_reader.c)
target_link_libraries(test_ascii_reader dl)
add_test(NAME test_ascii_reader COMMAND test_ascii_reader ${CMAKE_SOURCE_DIR}/tests/fixtures/simple_test.fex)
set_tests_properties(test_ascii_reader PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${FEX_TEST_PRELOAD}"
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests
)

# Regression test: fclose() of a .fex file must stop tracking its fd, so a
# regular file that reuses the fd number reads its real contents
add_executable(test_fclose_fd_reuse test_fclose_fd_reuse.c)
add_test(NAME test_fclose_fd_reuse COMMAND test_fclose_fd_reuse ${CMAKE_SOURCE_DIR}/tests/fixtures/test.fex)
set_tests_properties(test_fclose_fd_reuse PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${FEX_TEST_PRELOAD}"
)

# Regression test: openat() on a .fex file must return the same bytes and size
# as open()
add_executable(test_openat_matches_open test_openat_matches_open.c)
add_test(NAME test_openat_matches_open COMMAND test_openat_matches_open)
set_tests_properties(test_openat_matches_open PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${FEX_TEST_PRELOAD}"
)

# Regression test: __read_chk/__fread_chk/__fgets_chk (used by _FORTIFY_SOURCE
# builds) must return generated .fex content and keep their overflow check
add_executable(test_fortified_reads test_fortified_reads.c)
target_compile_options(test_fortified_reads PRIVATE -U_FORTIFY_SOURCE)
add_test(NAME test_fortified_reads COMMAND test_fortified_reads ${CMAKE_SOURCE_DIR}/tests/fixtures/test.fex)
set_tests_properties(test_fortified_reads PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${FEX_TEST_PRELOAD}"
)

# Regression test: open64/openat64/fopen64/lseek64/stat64/fstat64/fstatat64
# must behave like the plain functions on .fex files
add_executable(test_largefile_variants test_largefile_variants.c)
add_test(NAME test_largefile_variants COMMAND test_largefile_variants ${CMAKE_SOURCE_DIR}/tests/fixtures/test.fex)
set_tests_properties(test_largefile_variants PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${FEX_TEST_PRELOAD}"
)

# Regression test: copy_file_range() from a .fex file copies the generated code
add_executable(test_copy_file_range test_copy_file_range.c)
add_test(NAME test_copy_file_range COMMAND test_copy_file_range ${CMAKE_SOURCE_DIR}/tests/fixtures/test.fex)
set_tests_properties(test_copy_file_range PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${FEX_TEST_PRELOAD}"
)

# Regression test: splice() from a .fex file moves the generated code, and never
# blocks on a full pipe
add_executable(test_splice test_splice.c)
add_test(NAME test_splice COMMAND test_splice)
set_tests_properties(test_splice PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${FEX_TEST_PRELOAD}"
    TIMEOUT 60
)

# Regression test: statx() reports the generated size of .fex files
add_executable(test_statx test_statx.c)
add_test(NAME test_statx COMMAND test_statx ${CMAKE_SOURCE_DIR}/tests/fixtures/test.fex)
set_tests_properties(test_statx PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${FEX_TEST_PRELOAD}"
)
