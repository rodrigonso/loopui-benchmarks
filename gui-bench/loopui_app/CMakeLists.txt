cmake_minimum_required(VERSION 3.25)

project(LoopUIGuiBench LANGUAGES CXX)

find_package(LoopUI REQUIRED)

# HARNESS enables `loopui dev` / screenshot verification in Debug; Release strips the harness
# and compiles with full LTO, matching standard LoopUI Release builds.
loopui_add_app(LoopUIGuiBench HARNESS SOURCES src/main.cpp src/spec.h)
