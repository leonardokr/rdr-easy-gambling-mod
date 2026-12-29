cmake_minimum_required(VERSION 3.20)
project(RDR_EasyGambling LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(RDR_EasyGambling SHARED
    src/main.cpp
    src/core/i18n.cpp
    src/core/theme.cpp
    src/core/rdr_engine.cpp
    src/core/rdr_input.cpp
    src/core/draw_primitives.cpp
    src/core/overlay_host.cpp
    src/games/poker/poker_game.cpp
    src/games/blackjack/blackjack_game.cpp
    src/games/liars_dice/liars_dice_game.cpp
    src/games/five_finger_fillet/fillet_game.cpp
    src/games/horseshoes/horseshoes_game.cpp
    src/games/arm_wrestling/arm_wrestling_game.cpp
)

set_target_properties(RDR_EasyGambling PROPERTIES
    OUTPUT_NAME "RDR.EasyGambling"
    SUFFIX ".asi"
    PREFIX ""
)

target_include_directories(RDR_EasyGambling PRIVATE src)

target_compile_definitions(RDR_EasyGambling PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)

if(MSVC)
    target_compile_options(RDR_EasyGambling PRIVATE /W4 /O2 /EHa)
endif()

target_link_libraries(RDR_EasyGambling PRIVATE
    user32
    gdi32
    gdiplus
    dwmapi
)

add_custom_command(TARGET RDR_EasyGambling POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:RDR_EasyGambling>/RDR.EasyGambling/lang"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:RDR_EasyGambling>/RDR.EasyGambling/themes"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/config/RDR.EasyGambling.ini"
        "$<TARGET_FILE_DIR:RDR_EasyGambling>/RDR.EasyGambling.ini"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/lang"
        "$<TARGET_FILE_DIR:RDR_EasyGambling>/RDR.EasyGambling/lang"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/themes"
        "$<TARGET_FILE_DIR:RDR_EasyGambling>/RDR.EasyGambling/themes"
)

add_executable(test_easy_gambling
    tests/test_easy_gambling.cpp
    src/core/i18n.cpp
    src/core/theme.cpp
    src/core/rdr_input.cpp
)
target_include_directories(test_easy_gambling PRIVATE src)
target_link_libraries(test_easy_gambling PRIVATE user32)
if(MSVC)
    target_compile_options(test_easy_gambling PRIVATE /EHa)
endif()
target_compile_definitions(test_easy_gambling PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
    PROJECT_SOURCE_DIR_W=L"${CMAKE_SOURCE_DIR}"
)
