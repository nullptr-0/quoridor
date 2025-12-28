cmake_minimum_required(VERSION 3.14)
project(quoridor_test CXX)
set(CMAKE_CXX_STANDARD 20)

add_executable(quoridor_test
  test_engine.cpp
  mini_main.cpp
)
