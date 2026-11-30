cmake_minimum_required(VERSION 3.20)
project(humno_setup VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(installer/cmake/humno-core.cmake)
add_compile_definitions(HUMNO_VERSION="${PROJECT_VERSION}")

enable_testing()

add_subdirectory(src)
add_subdirectory(tests)
