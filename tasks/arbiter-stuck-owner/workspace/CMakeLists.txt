cmake_minimum_required(VERSION 3.20)
project(tray_lift CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(LIFT_SANITIZE "Build with a sanitizer: address, thread or OFF" OFF)

find_package(Threads REQUIRED)

if(LIFT_SANITIZE STREQUAL "address")
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
elseif(LIFT_SANITIZE STREQUAL "thread")
  add_compile_options(-fsanitize=thread)
  add_link_options(-fsanitize=thread)
endif()

add_library(lift src/arbiter.cpp src/stacker.cpp)
target_include_directories(lift PUBLIC include)
target_link_libraries(lift PUBLIC Threads::Threads)
target_compile_options(lift PRIVATE -Wall -Wextra)


enable_testing()
file(GLOB LIFT_TESTS CONFIGURE_DEPENDS tests/*.cpp)
foreach(test_src ${LIFT_TESTS})
  get_filename_component(test_name ${test_src} NAME_WE)
  add_executable(${test_name} ${test_src})
  target_link_libraries(${test_name} PRIVATE lift)
  add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()
