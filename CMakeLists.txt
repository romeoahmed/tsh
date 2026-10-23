cmake_minimum_required(VERSION 4.4)
project(tsh LANGUAGES C)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
add_compile_definitions(_GNU_SOURCE)

add_library(tshcore STATIC
    src/builtin.c
    src/exec.c
    src/job.c
    src/parse.c
    src/sig.c
)
target_include_directories(tshcore PUBLIC src)

add_executable(tsh src/main.c)
target_link_libraries(tsh PRIVATE tshcore)

enable_testing()
add_subdirectory(tests)
