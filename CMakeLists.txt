cmake_minimum_required(VERSION 3.14)
project(mp3tagconv VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- Options ---
option(BUILD_TESTS "Build unit tests" ON)
option(BUILD_CLI   "Build CLI frontend" ON)

# --- Dependencies ---
find_package(PkgConfig REQUIRED)

# iconv (may be built-in on glibc systems)
find_package(Iconv)
if(NOT Iconv_FOUND)
    # On glibc systems iconv is part of libc
    set(Iconv_LIBRARIES "")
    set(Iconv_IS_BUILT_IN TRUE)
endif()

# uchardet for automatic encoding detection
pkg_check_modules(UCHARDET REQUIRED uchardet)

# --- Core library ---
add_library(mp3tagconv
    src/encoding.c
    src/id3v1.c
    src/id3v2.c
    src/converter.c
)

target_include_directories(mp3tagconv
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${UCHARDET_INCLUDE_DIRS}
)

target_link_libraries(mp3tagconv
    PRIVATE
        ${UCHARDET_LIBRARIES}
        ${Iconv_LIBRARIES}
)

target_compile_options(mp3tagconv PRIVATE -Wall -Wextra -Wpedantic)

# --- CLI frontend ---
if(BUILD_CLI)
    add_executable(mp3tagconv-cli cli/main.c)
    target_link_libraries(mp3tagconv-cli PRIVATE mp3tagconv)
    target_compile_options(mp3tagconv-cli PRIVATE -Wall -Wextra -Wpedantic)
    set_target_properties(mp3tagconv-cli PROPERTIES OUTPUT_NAME mp3tagconv)
endif()

# --- Tests ---
if(BUILD_TESTS)
    enable_testing()
    pkg_check_modules(CMOCKA REQUIRED cmocka)

    function(add_unit_test test_name test_source)
        add_executable(${test_name} ${test_source})
        target_link_libraries(${test_name}
            PRIVATE
                mp3tagconv
                ${CMOCKA_LIBRARIES}
                ${UCHARDET_LIBRARIES}
                ${Iconv_LIBRARIES}
        )
        target_include_directories(${test_name}
            PRIVATE
                ${CMOCKA_INCLUDE_DIRS}
                ${UCHARDET_INCLUDE_DIRS}
        )
        target_compile_options(${test_name} PRIVATE -Wall -Wextra)
        add_test(NAME ${test_name} COMMAND ${test_name})
    endfunction()

    add_unit_test(test_encoding  tests/test_encoding.c)
    add_unit_test(test_id3v1     tests/test_id3v1.c)
    add_unit_test(test_id3v2     tests/test_id3v2.c)
    add_unit_test(test_converter tests/test_converter.c)
endif()
