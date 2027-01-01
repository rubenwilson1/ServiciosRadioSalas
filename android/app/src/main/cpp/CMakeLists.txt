cmake_minimum_required(VERSION 3.22)
project(talk CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# El nucleo del cliente es el mismo del proyecto: cliente/nucleo.h y src/*.h.
set(RAIZ "${CMAKE_CURRENT_SOURCE_DIR}/../../../../..")

add_library(talk SHARED cliente-jni.cpp)
target_include_directories(talk PRIVATE "${RAIZ}" "${RAIZ}/cliente")
target_compile_options(talk PRIVATE -Wall -Wextra)
