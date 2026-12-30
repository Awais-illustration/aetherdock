cmake_minimum_required(VERSION 3.16)
project(aetherdock_win32 LANGUAGES C)

add_executable(aetherdock WIN32 main_win32.c)
target_link_libraries(aetherdock opengl32 dwmapi shell32 gdi32 user32 advapi32)
target_compile_features(aetherdock PRIVATE c_std_11)
