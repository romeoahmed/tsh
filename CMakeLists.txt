cmake_minimum_required(VERSION 4.4)
project(tsh LANGUAGES C)

# Set and required, the standard always appears as -std=gnu23, which
# clang-tidy and clangd need even where GCC already defaults to C23.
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

enable_testing()
add_subdirectory(tests)
