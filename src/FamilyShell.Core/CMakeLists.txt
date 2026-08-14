cmake_minimum_required(VERSION 3.20)
project(FamilyShell LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(FamilyShell.Core STATIC
  src/config_store.cpp
  src/auth_service.cpp
  src/win32_desktop.cpp
  src/wallpaper.cpp
  src/autostart.cpp
  src/desktop_shell_service.cpp
  src/json_util.cpp
  src/start_menu_enumerator.cpp
)

target_include_directories(FamilyShell.Core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../3rd-party/rapidjson/include
)

target_compile_definitions(FamilyShell.Core
  PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

target_link_libraries(FamilyShell.Core
  PUBLIC
    shell32
    user32
    advapi32
    bcrypt
    gdi32
)
