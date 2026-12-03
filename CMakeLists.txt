cmake_minimum_required(VERSION 3.16)
project(ProjetoExtensao LANGUAGES C CXX)

if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

include(FetchContent)

option(FTXUI_USE_SYSTEM_PACKAGE
       "Usar uma instalação do FTXUI fornecida pelo sistema"
       OFF)

set(GOOGLE_DRIVE_CLIENT_ID "" CACHE STRING
    "Client ID OAuth do tipo Aplicativo para computador")
set(GOOGLE_DRIVE_CLIENT_SECRET "" CACHE STRING
    "Client Secret OAuth do tipo Aplicativo para computador")

find_package(OpenSSL REQUIRED COMPONENTS Crypto)

FetchContent_Declare(
    sqlite3
    URL https://www.sqlite.org/2025/sqlite-amalgamation-3500400.zip
)
FetchContent_MakeAvailable(sqlite3)

add_library(sqlite3 STATIC "${sqlite3_SOURCE_DIR}/sqlite3.c")
target_include_directories(sqlite3 PUBLIC "${sqlite3_SOURCE_DIR}")

if(FTXUI_USE_SYSTEM_PACKAGE)
    find_package(ftxui CONFIG REQUIRED)
else()
    FetchContent_Declare(
        ftxui
        GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
        GIT_TAG v7.0.3
    )
    FetchContent_MakeAvailable(ftxui)
endif()

add_executable(sistema
        codigo/main.cpp
        codigo/util.cpp
        codigo/ui.cpp
        codigo/telas_estoque.cpp
        codigo/telas_vendas.cpp
        codigo/google_drive.cpp
)

target_compile_features(sistema PRIVATE cxx_std_17)
set_target_properties(sistema PROPERTIES CXX_EXTENSIONS OFF)
target_include_directories(sistema PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/codigo")
target_compile_definitions(sistema PRIVATE
    "GOOGLE_DRIVE_CLIENT_ID=\"${GOOGLE_DRIVE_CLIENT_ID}\""
    "GOOGLE_DRIVE_CLIENT_SECRET=\"${GOOGLE_DRIVE_CLIENT_SECRET}\"")
target_link_libraries(sistema PRIVATE
    ftxui::component ftxui::dom ftxui::screen sqlite3 OpenSSL::Crypto)

if(WIN32)
    target_link_libraries(sistema PRIVATE shell32 advapi32 ws2_32)
else()
    target_link_libraries(sistema PRIVATE pthread dl m)
endif()

enable_testing()

add_executable(repositorio_teste
        codigo/util.cpp
        codigo/google_drive.cpp
        tests/repositorio_test.cpp
)
target_compile_features(repositorio_teste PRIVATE cxx_std_17)
target_include_directories(repositorio_teste PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/codigo")
target_link_libraries(repositorio_teste PRIVATE sqlite3 OpenSSL::Crypto)
if(WIN32)
    target_link_libraries(repositorio_teste PRIVATE shell32 advapi32 ws2_32)
else()
    target_link_libraries(repositorio_teste PRIVATE pthread dl m)
endif()

add_test(NAME repositorio_sqlite COMMAND repositorio_teste)
