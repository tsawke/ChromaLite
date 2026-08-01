cmake_minimum_required(VERSION 3.24)
project(ChromaLite VERSION 0.1.0 LANGUAGES CXX RC)

add_executable(ChromaLite WIN32
    src/main.cpp
    src/MonitorService.cpp
    src/SettingsStore.cpp
    src/ChromaLite.rc
)

target_compile_features(ChromaLite PRIVATE cxx_std_20)
target_compile_definitions(ChromaLite PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00
)

if(MSVC)
    target_compile_options(ChromaLite PRIVATE /W4 /permissive- /utf-8 /EHsc)
    set_property(TARGET ChromaLite PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

target_link_libraries(ChromaLite PRIVATE
    d2d1 dwrite dxva2 dwmapi shell32 shlwapi gdi32 user32 comctl32 ole32 advapi32
)

set_target_properties(ChromaLite PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
)
