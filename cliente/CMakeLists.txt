cmake_minimum_required(VERSION 3.20)
project(ServiciosDeRadioTalk CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (MSVC)
    add_compile_options(/utf-8 /W3)
endif()

find_package(wxWidgets REQUIRED COMPONENTS core base)
include(${wxWidgets_USE_FILE})

add_executable(ServiciosDeRadioTalk WIN32 app.cpp)
add_executable(ServiciosDeRadioTalk-servidor ../src/servidor.cpp)
target_compile_definitions(ServiciosDeRadioTalk-servidor PRIVATE SRSALAS_SIN_MP3)
target_include_directories(ServiciosDeRadioTalk PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(ServiciosDeRadioTalk PRIVATE ${wxWidgets_LIBRARIES})
if (WIN32)
    target_link_libraries(ServiciosDeRadioTalk PRIVATE ws2_32 winhttp ole32)
    target_link_libraries(ServiciosDeRadioTalk-servidor PRIVATE ws2_32)
endif()
