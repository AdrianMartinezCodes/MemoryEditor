cmake_minimum_required(VERSION 3.16)
project(MemoryEditor VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)

option(MEMORYEDITOR_WERROR "Treat compiler warnings as errors" OFF)
option(MEMORYEDITOR_SIGN "Ad-hoc sign MemoryEditor with the debugger entitlement so it runs without sudo" OFF)
add_compile_options(-Wall -Wextra)
if(MEMORYEDITOR_WERROR)
    add_compile_options(-Werror)
endif()

configure_file(MemoryEditorConfig.h.in MemoryEditorConfig.h)

add_subdirectory(MemoryFunctions)

add_executable(MemoryEditor src/MemoryEditor.cpp)
target_link_libraries(MemoryEditor PRIVATE MemoryFunctions)
target_include_directories(MemoryEditor PRIVATE "${PROJECT_BINARY_DIR}")
if(MEMORYEDITOR_SIGN)
    add_custom_command(TARGET MemoryEditor POST_BUILD
        COMMAND codesign --force --sign - --entitlements "${PROJECT_SOURCE_DIR}/MemoryEditor.entitlements"
                "$<TARGET_FILE:MemoryEditor>"
        COMMENT "Signing MemoryEditor with the debugger entitlement")
endif()

# The tutorial target program.
add_executable(dummyprogram tutorial/dummyprogram.cpp)

enable_testing()
add_executable(RemoteProcessTest tests/RemoteProcessTest.cpp)
target_link_libraries(RemoteProcessTest PRIVATE MemoryFunctions)
add_test(NAME RemoteProcessTest COMMAND RemoteProcessTest)

install(TARGETS MemoryEditor DESTINATION bin)
