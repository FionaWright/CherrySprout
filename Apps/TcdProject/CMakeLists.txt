file(GLOB_RECURSE PROJECT_SOURCES "${CMAKE_SOURCE_DIR}/Apps/TcdProject/Source/*.cpp")
file(GLOB_RECURSE PROJECT_HEADERS "${CMAKE_SOURCE_DIR}/Apps/TcdProject/Headers/*.h")

add_executable(TcdProject WIN32
        Source/main.cpp
        ${PROJECT_SOURCES}
        ${PROJECT_HEADERS}
        ${CMAKE_SOURCE_DIR}/Assets/Resources/CherrySprout.rc
        ${CMAKE_SOURCE_DIR}/Assets/Resources/Resources.h
)

target_compile_options(TcdProject PRIVATE
        $<$<CONFIG:Debug>:/Zi /Od /RTC1>
)

target_link_libraries(TcdProject PRIVATE client ProjectOptions)
set_target_properties(TcdProject PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
)

target_include_directories(TcdProject PRIVATE
        ${CMAKE_SOURCE_DIR}
        "${CMAKE_SOURCE_DIR}/Apps/TcdProject/Headers"
)

# copy .dlls to output directory
add_custom_command(TARGET TcdProject POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:WinPixEventRuntime>
        $<TARGET_FILE_DIR:TcdProject>
)
add_custom_command(TARGET TcdProject POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${DXC_DLLS}
        $<TARGET_FILE_DIR:TcdProject>
)

add_custom_command(TARGET TcdProject POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
        "${USD_BIN_DIR}"
        $<TARGET_FILE_DIR:TcdProject>
)

add_custom_command(TARGET TcdProject POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${FFMPEG_EXECUTABLE}"
        "$<TARGET_FILE_DIR:TcdProject>/ffmpeg.exe")

wis_install_dx_win32(TcdProject)