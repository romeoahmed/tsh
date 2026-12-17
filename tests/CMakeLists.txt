find_package(Python3 3.12 REQUIRED COMPONENTS Interpreter)
add_executable(trapsig trapsig.c)

add_test(
    NAME batch
    COMMAND
        Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/test_batch.py
        $<TARGET_FILE:tsh> BUILD_DEPENDS test_batch.py
)

foreach(
    scenario
    IN
    ITEMS interrupt suspend ttin bgkill current reader batch startup
)
    add_test(
        NAME pty.${scenario}
        COMMAND
            Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/test_pty.py
            $<TARGET_FILE:tsh> $<TARGET_FILE:trapsig> Terminal.test_${scenario}
            BUILD_DEPENDS test_pty.py
    )
endforeach()
