cmake_minimum_required(VERSION 4.5)
project(tsh LANGUAGES C)

# Use the same GNU C23 dialect in the compiler, clang-tidy and clangd.
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

add_library(tshcore STATIC
    src/builtin.c
    src/exec.c
    src/job.c
    src/parse.c
    src/sig.c
)
target_sources(tshcore PUBLIC FILE_SET HEADERS BASE_DIRS src FILES src/tsh.h)
target_compile_definitions(tshcore PUBLIC _GNU_SOURCE)

add_executable(tsh src/main.c)
target_link_libraries(tsh PRIVATE tshcore)

set(CACHE{CLANG_FORMAT} TYPE STRING
    HELP "clang-format executable for the format test" VALUE "")
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
