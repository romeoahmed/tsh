foreach(name IN ITEMS parse job)
    add_executable(test_${name} test_${name}.c)
    target_link_libraries(test_${name} PRIVATE tshcore)
    add_test(NAME unit.${name} COMMAND test_${name})
endforeach()

add_executable(trapsig trapsig.c)
add_executable(pty pty.c)
target_compile_definitions(pty PRIVATE _GNU_SOURCE)
foreach(scenario IN ITEMS interrupt suspend ttin bgkill notfound)
    add_test(NAME pty.${scenario} COMMAND pty $<TARGET_FILE:tsh> ${scenario})
    set_property(TEST pty.${scenario} PROPERTY ENVIRONMENT_MODIFICATION
        PATH=path_list_prepend:$<TARGET_FILE_DIR:trapsig>)
endforeach()

set(CACHE{CLANG_FORMAT} TYPE STRING HELP "clang-format command for the format test"
    VALUE clang-format)
file(GLOB_RECURSE sources CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/src/*.[ch]
    ${PROJECT_SOURCE_DIR}/tests/*.[ch])
add_test(NAME format COMMAND ${CLANG_FORMAT} --dry-run --Werror ${sources})
