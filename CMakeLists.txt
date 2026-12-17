cmake_minimum_required(VERSION 4.5)
project(tsh LANGUAGES C)

# Use the same GNU C23 dialect in the compiler, clang-tidy and clangd.
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

add_executable(
    tsh
    src/main.c
    src/builtin.c
    src/exec.c
    src/job.c
    src/parse.c
    src/tsh.h
)
target_compile_definitions(tsh PRIVATE _GNU_SOURCE)

set(CACHE{CLANG_FORMAT}
    TYPE STRING
    HELP "clang-format executable for the format test"
    VALUE ""
)
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)

    if(CLANG_FORMAT)
        get_target_property(sources tsh SOURCES)
        list(APPEND sources tests/trapsig.c)
        add_test(
            NAME format
            COMMAND "${CLANG_FORMAT}" --dry-run --Werror ${sources}
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            BUILD_DEPENDS
            ${sources}
            .clang-format
        )
    endif()
endif()
