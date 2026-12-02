cmake_minimum_required(VERSION 3.19)
project(QtScrcpyKeyMapEditorTests LANGUAGES CXX)

enable_testing()
set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

set(APP_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../QtScrcpy")
add_executable(keymap_editor_test
    keymap_editor_test.cpp
    "${APP_SOURCE}/ui/keymapeditor.cpp"
    "${APP_SOURCE}/ui/keymapeditor.h"
    "${APP_SOURCE}/ui/keymapeditorproperties.cpp"
    "${APP_SOURCE}/ui/keymapvisual.cpp"
    "${APP_SOURCE}/util/keymapfiles.cpp"
)
target_include_directories(keymap_editor_test PRIVATE "${APP_SOURCE}/ui" "${APP_SOURCE}/util")
target_link_libraries(keymap_editor_test PRIVATE Qt${QT_VERSION_MAJOR}::Widgets)
if(MSVC)
    target_compile_options(keymap_editor_test PRIVATE /W3 /WX /utf-8)
    target_compile_definitions(keymap_editor_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_test(NAME keymap_editor COMMAND keymap_editor_test)
