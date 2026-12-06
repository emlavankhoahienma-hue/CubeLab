cmake_minimum_required(VERSION 3.20)
project(CubeLabCore CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CUBELAB_SANITIZE "Enable ASan+UBSan" OFF)

add_compile_options(-Wall -Wextra -Werror -Wunused -Wunreachable-code)
if(CUBELAB_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -O1 -g)
  add_link_options(-fsanitize=address,undefined)
else()
  add_compile_options(-O2)
endif()

file(GLOB_RECURSE CORE_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/CoreEngine/*.cpp)
add_library(cubelab_core STATIC ${CORE_SRC})
target_include_directories(cubelab_core PUBLIC ${CMAKE_SOURCE_DIR}/CoreEngine)
find_package(Threads REQUIRED)
target_link_libraries(cubelab_core PUBLIC Threads::Threads)

add_executable(alg_builder Tools/alg_builder/main.cpp)
target_link_libraries(alg_builder cubelab_core)

add_executable(test_basics Tests/cpp/test_cube_basics.cpp)
target_link_libraries(test_basics cubelab_core)

add_executable(test_exhaustive Tests/cpp/test_exhaustive.cpp)
target_link_libraries(test_exhaustive cubelab_core)
